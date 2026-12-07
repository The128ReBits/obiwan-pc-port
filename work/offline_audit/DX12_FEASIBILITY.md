# Viabilidad de un backend Direct3D 12

Fecha: 2026-12-06. Todo lo de este documento sale de código, del perfil offline (`PERF_PROFILE.md`) y de una sonda offline (`dx12_probe/`). No se ha arrancado el juego.

## 1. Conclusión

**No compensa ahora.** Se recomienda mantener Direct3D 11 y dejar Direct3D 12 para el final, como pide la lista de prioridades.

- **D3D11 no es el cuello de botella.** Su API cuesta ≈ 9 % del walk según el wrapper y ≈ 11 % según el muestreo (0,35–0,46 ms por frame de 1.900 draws). D3D12 solo podría recortar parte de ese trozo.
- **Lo caro está en otra parte.** El intérprete de métodos se lleva ≈ 25 % del walk, y la construcción de cada draw ≈ 1 µs por END (1,8–2 ms por frame). Ninguno de los dos cambia con D3D12.
- **D3D12 trae un riesgo nuevo y medido: tirones al crear pipelines.**
  - En D3D12 cada combinación de shader + blend + depth/stencil + raster + formatos es un objeto de pipeline (PSO).
  - En la RTX 5070 Ti, un PSO nuevo del draw principal cuesta **3,4–4,4 ms**, 27 ms en WARP. El blend state equivalente en D3D11 cuesta **≈ 0,004 ms**.
  - El renderer genera shaders en tiempo de ejecución: hasta 1.024 pixel shaders (HWPS) y 512 vertex programs (HWVP), × estados. Sin una caché de PSO persistente y compilación asíncrona, cada combinación nueva sería un tirón visible.
- **La única ganancia grande que D3D12 abre es bindless.**
  - Lo que corta la fusión de draws es el cambio de textura: `1B00` provoca 265 vaciados por frame, y 1.900 draws acaban en 312 envíos.
  - Con descriptores bindless se podría fusionar a través de esos cambios.
  - Eso es un rediseño del batching, no un port, y solo merece la pena si un perfil en partida demuestra que los envíos limitan.

## 2. Lo medido: sonda offline (`dx12_probe/`)

`dx12_probe.c` compila el HLSL del renderer **sin tocarlo** (`s_hlsl_src` de `nv2a_d3d11_shaders.h`, incluido por `/I`). Con él crea los pipelines reales y dibuja. No carga el juego, ni partidas, ni ventanas.

- Ejecutar: `work\offline_audit\dx12_probe\compilar.cmd [warp|hardware|all]`.
- Salida completa: `logs/dx12_probe.txt`.
- Compila con `/W4 /analyze` sin avisos.

| Comprobación | WARP | RTX 5070 Ti |
|---|---|---|
| Dispositivo D3D12 a feature level 11_0 (el mismo que pide el renderer) | PASS | PASS |
| Resource binding tier | 3 | 3 |
| `PSSpecifiedStencilRef` (para `ps_sres`) | sí | **no**: se usa `ps_sres_bit`, igual que en D3D11 hoy |
| 21 puntos de entrada del HLSL compilan con SM 5.0 | PASS (6,5–6,7 s en total, en CPU) | — |
| Root signature con los registros del renderer (b0-b4, t0-t8, s0-s3) | PASS | PASS |
| 18 pipelines del renderer (draw, clear, present SDR/HDR10/scRGB, copy, menú, resolves MSAA, sondas, reparación de sombras, FXAA) | 18/18 | 18/18 |
| Coste de esos 18 PSO, frío (sin caché del driver) | 207 ms, peor 141 ms | **1.680 ms, peor 1.275 ms** (`ps_main`) |
| Coste de esos 18 PSO, caliente (caché del driver) | 56 ms, peor 28 ms | 23 ms, peor 4,5 ms |
| 64 variantes de blend del draw principal: D3D12 PSO | 27–28 ms cada una | **3,4–4,4 ms cada una**, peor 15 ms (sin mejora en la 2.ª pasada) |
| Los mismos 64 blend states en D3D11 | 0,11–0,13 ms en total | 0,21–0,24 ms en total |
| Dibujo real: clear + `vs_quad`/`ps_clear` con CBV raíz b2, copia a readback, fence, comprobación de 2 píxeles | PASS (FFFF00 / 203040) | PASS (FFFF00 / 203040), ida y vuelta 2 ms |

Lectura:

- El HLSL y el modelo de registros del renderer **funcionan en D3D12 sin cambios**. El port no exige reescribir shaders.
- El coste está en el modelo de estados. D3D11 crea blend, depth y raster por separado y casi gratis; el renderer ya los cachea (`gstate_find`, LRU de 128 por tipo). D3D12 los funde en un PSO caro.
- Con una caché de PSO en disco (`ID3D12PipelineLibrary`) la segunda vez sale barata. Pero **la primera vez en cada nivel** seguiría dando tirones de varios ms por combinación nueva, salvo con compilación asíncrona y un camino de reserva mientras tanto.

## 3. Superficie D3D11 que habría que portar

- Medido con grep sobre `src/kernel/gpu_tt` y `src/video` (el backend del juego).
- `src/d3d/` es el camino HLE D3D8 antiguo y no forma parte del renderer TT.
- **426 llamadas** a métodos de `ID3D11Device`/`ID3D11DeviceContext` en 11 archivos, ≈ 8.500 líneas de backend (`nv2a_d3d11.inc` 5.862).

| D3D11 (sitios de llamada) | Equivalente D3D12 | Dificultad |
|---|---|---|
| `UpdateSubresource` (32) | Anillo de subida (upload heap) + `CopyBufferRegion`/`CopyTextureRegion` + barreras | Alta: 32 sitios, cada uno con su sincronización |
| `Map`/`Unmap` DISCARD / NO_OVERWRITE (4 / 11): anillos de vértices, índices y constantes | Upload heap mapeado de forma persistente, por frame, con fence | Media: el patrón de anillo ya existe |
| `Map` READ de staging (6, dos con `DO_NOT_WAIT`) | Readback heap + fence; `DO_NOT_WAIT` = consultar el valor del fence | Media |
| `PSSetShaderResources` (29), `PSSetSamplers` (7) | Tablas de descriptores en heaps visibles a shader; anillo de descriptores por frame | Media-alta |
| `OMSetRenderTargets` (21), `CopyResource` (6), `CopySubresourceRegion` (7) | Heaps RTV/DSV + **barreras de estado explícitas** (RT ↔ SRV ↔ copia) | **Alta**: D3D11 resuelve los riesgos solo; render-to-texture y los cambios de superficie (`0304`) pasan a ser responsabilidad nuestra. Fuente principal de bugs |
| `OMSetBlendState` (15), `OMSetDepthStencilState` (13), `RSSetState` (11), `IASetInputLayout` (11), `VS/PSSetShader` (31) | Todo en el PSO: caché con clave VS × PS × blend × DS × RS × IL × formatos × MSAA × tipo de topología | **Alta**, y con riesgo de tirones (§2) |
| Shaders en tiempo de ejecución (`D3DCompile` en 5 sitios: HWPS, HWVP ×2, FF VS, FF GS) | Igual (DXBC SM 5.0 vale en D3D12), pero cada shader nuevo implica PSO nuevos | Media; `hwvp_thread` ya compila en segundo plano |
| `GenerateMips` (1) | No existe en D3D12: compute shader propio | Baja-media |
| `CreateGeometryShaderWithStreamOutput` + `SOSetTargets` (FF, `nv2a_d3d11_ff.inc`) | Stream output existe en D3D12 (PSO con `StreamOutput`, contador de bytes en buffer) | Media |
| `ResolveSubresource` (4) | Existe (con estados `RESOLVE_SOURCE/DEST`); el resolve de profundidad ya es por shader (`ps_zres`) | Baja |
| Queries de timestamp (`pass_timing`, solo con medición) | Query heap + `ResolveQueryData` | Baja |
| `GetDeviceRemovedReason`, recuperación (`GPU_INIT_CHECK`, `GPU_LOST_WINDOW`) | Reescribir: en D3D12 la pérdida llega por fence/`Present`, y hay que soltar todo y recrear | Media |
| Contexto inmediato desde varios hilos (`gpu_vx_thread`, `hwvp_thread`, `sw3d_rt_thread`) | Listas de comandos por hilo (ganancia potencial) | Media |

### Registros: un detalle que la sonda deja claro

- En D3D11 cada etapa tiene sus propios slots.
- El renderer lo aprovecha:
  - el VS de HWVP usa `b2` para 192 constantes (`cbuffer VPC`, 3 KB);
  - el PS usa `b2` para `clear_color` (`CLC`);
  - el VS fijo (`nv2a_d3d11_ff.inc`) usa `b0`/`b3`;
  - HWVP lee el anillo de vértices por `t14`/`t15`.
- En D3D12 la root signature tendría que separar parámetros por visibilidad:
  - **VS:** CBV b0, b2, b3 + tabla t14-t15;
  - **PS:** CBV b1, b2, b3, b4 + tabla t0-t8 + tabla s0-s3.
- Son ≈ 19 DWORD de 64, así que cabe holgado.
- La sonda solo cubre el lado PS más `vs_main`/`vs_quad` (visibilidad ALL), que no choca.

## 4. Qué haría falta si algún día se hace

1. **Backend opcional** tras un interruptor (`RECOMP_GPU_API=12`), con D3D11 como opción por defecto y reserva. Mismo HLSL y mismo `nv2a_pb_exec.c`; solo cambia la capa `gpu_*`.
2. **Caché de PSO en tres niveles:**
   - en memoria, con hash de la clave completa;
   - `ID3D12PipelineLibrary` en disco, por adaptador y driver;
   - compilación asíncrona en un hilo. Mientras compila, ese draw usa un PSO genérico ya creado (p. ej. blend por shader) o el camino D3D11/software.
3. **Seguimiento de estados de recursos** por superficie `GSurf`: es lo que más bugs daría. Los tests de `cases.inc` (render-to-texture, cambio de RT, pérdida de dispositivo, barridos de fallos de asignación) valdrían tal cual con un backend D3D12 en perf.exe.
4. **Anillos de subida y readback con fences**, reaprovechando el diseño de anillo actual.
5. **Solo después, bindless** para fusionar a través de `1B00`: tablas de SRV indexadas por draw (SM 5.1 con rangos sin límite, binding tier 3 en ambos adaptadores) y el índice de textura en el anillo de constantes.

**Tamaño estimado:**
- Reescribir la capa de ≈ 8.500 líneas y 426 llamadas, más PSO, barreras y fences nuevos.
- Es un proyecto de varias semanas y no cabe en esta auditoría.
- La ganancia acotada por el perfil es como mucho ≈ 0,3–0,4 ms por frame de API, más lo que diera bindless (sin medir).

## 5. Alternativas más baratas, en D3D11

- **Recortar Map/Unmap** (el grueso de ese 11 %): 2 Map + 2 Unmap por envío. Se podrían agrupar los anillos de vértices e índices en un solo buffer y un solo Map por envío. Eso dejaría las llamadas Map/Unmap en la mitad (es una estimación, sin medir).
- **Fusionar a través de cambios de textura sin bindless:** cuando varias texturas consecutivas tienen el mismo tamaño y formato (fuentes, HUD, partículas), copiarlas a un `Texture2DArray` y pasar el índice de capa por vértice. Sirve en D3D11 y cubre parte de los 265 vaciados; habría que medir en partida qué fracción.
- **El intérprete** (≈ 25 %) y **la construcción del draw** (≈ 1 µs/END) siguen siendo el mayor margen, y no dependen de la API.

## 6. Estado en el informe

- **Investigado, pendiente:** port a D3D12 (no recomendado ahora; §1).
- **Demostrado offline:** el HLSL del renderer y su modelo de registros funcionan en D3D12 (18/18 PSO, dibujo correcto en WARP y NVIDIA). El coste de PSO por combinación está medido (§2).
- **Requiere partida:** cuántas combinaciones únicas de estado usa el juego por nivel, lo que dimensiona la caché de PSO y los tirones. El frame de `perf.exe` es sintético y no sirve para contarlas.
