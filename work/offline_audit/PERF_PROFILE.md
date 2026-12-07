# Perfil offline del renderer Direct3D 11 (sin abrir el juego)

Fecha: 2026-12-06. Árbol: `work/xboxrecomp-claude-completo9` (sin commit).

## 1. Cómo se mide

**Harness:** `tests/perf_offline/perf.c`, que se compila con `compilar.cmd` y se ejecuta con `run_all.cmd`.

**Qué incluye:**
- El renderer de producción se compila tal cual dentro de esta unidad: `nv2a_gpu_tt.c` incluye `gpu_tt/kernel/nv2a_pb_exec.c`, `nv2a_sw3d.inc` y `nv2a_d3d11.inc`.
- Se añaden los shims del juego (`nv2a_gpu_tt_shims.c`) y stubs del runtime.
- **No se carga ningún binario del juego, ni ISO, ni partida.**
- La memoria del invitado es un bloque de 64 MB del host.

**El frame sintético:**
- Imita la forma del frame medido de L05_7: unos 1.900 draws repartidos en 8 segmentos (kicks).
- Son 118.827 palabras de pushbuffer.
- Mezcla de draws:
  - 700 listas de triángulos con índices de 16 bits;
  - 400 strips de 16 bits;
  - 200 fans con índices de 32 bits o draw-arrays;
  - 300 quads inline (0x1818);
  - 300 quads de HUD.
- Hay 3 programas de vértice y 16 texturas.
- Las constantes de matriz cambian por draw y cada frame.

**El walker del harness:**
- Repite lo que hacen `nv2a_pb_scan.c` (`pb_segment_params`: ack cada 256 palabras, bulk de 0x0B80-0x0BFF y 0x1800/0x1808/0x1818) y el ejecutor exterior (`nv2a_pb_exec_stream` / `nv2a_pb_exec_method` con su keep list).
- Así el renderer recibe las mismas llamadas en el mismo orden.

**Contabilidad de llamadas a Direct3D 11:**
- Cada llamada del renderer pasa por un wrapper que cuenta llamadas y tiempo (rdtsc) por categoría: draw, upload, map, unmap, bind, present...
- A la vez están activos los timers propios del renderer (`RECOMP_PERFRT`, fases PT) y los contadores de motivos de flush / no-merge añadidos en esta auditoría (solo con `RECOMP_PERFRT`).

**Modos del harness:**

| Modo | Qué mide | Coste propio |
|---|---|---|
| normal | walk, present, fases PT, llamadas D3D, contadores | timers PT ≈ 0,1 ms/frame (medido con `RECOMP_PERFRT=0`) |
| `--classes` | tiempo inclusivo por clase de método (rdtsc por llamada) | infla el walk ≈ 15 % |
| `--sample` | muestreo de pila del hilo que camina, cada ~50 µs (SuspendThread + StackWalk64) | el tiempo de una ejecución muestreada no vale; los porcentajes sí. ms = porcentaje × `--walk-ms` |
| `--menu` | deja `g_ws_cam_tick` a 0 (frame de menú). Por defecto es frame de juego: a 16:9 los quads de HUD toman el camino de HUD panorámico | — |

**Adaptadores:**
- **Hardware:** NVIDIA GeForce RTX 5070 Ti.
- **WARP:** Microsoft Basic Render Driver. Sus tiempos de GPU y de `Map(DISCARD)` reflejan la rasterización por CPU de WARP, no el renderer.

## 2. Resultados de base (hardware, 1.900 draws, sin cambios en el renderer)

### Tiempos por frame

| Ejecución | walk media | walk mediana | p95 | present | draws D3D | envíos | fusionados |
|---|---|---|---|---|---|---|---|
| 4:3 (`perf_hw_4x3.txt`) | 3,763 ms | 3,755 | 5,139 | 0,119 | 313 | 312 | 1.588 |
| 4:3 (run_all, otra pasada) | 4,285 | 4,038 | — | 0,112 | 313 | 312 | 1.588 |
| 4:3 `RECOMP_PERFRT=0` | 3,955 | 3,915 | — | 0,120 | 313 | 312 | 1.588 |
| 4:3 sin bulk (`RECOMP_FIX_PB_LIVE_BULK=0`) | 5,938 | 5,612 | — | 0,127 | 313 | 312 | 1.588 |
| 16:9 menú | 4,162 | 3,988 | 5,499 | 0,094 | 313 | 312 | 1.588 |
| 16:9 juego (`perf_hw_16x9_game.txt`) | 4,432 | 4,364 | 6,003 | 0,111 | 513 | 212 | 1.388 |

**Ruido entre pasadas:** ≈ 7 % en la mediana del walk. Por eso los antes/después de `CHANGES.md` se miden alternando binarios A y B varias veces.

**Bulk streams:** apagarlos sube el walk +1,6 ms (+40 %). Son la optimización existente que más pesa; hay que mantenerlos.

**16:9 en juego:**
- Los 300 quads de HUD (programa de 3 instrucciones) van al camino de CPU: `old path: hud 300/frame`.
- Coste: +0,6 ms de `batch` (≈ 2 µs por quad), +200 draws D3D y +0,21 ms de `transform`.

### Fases del renderer (timers PT, 4:3, ms/frame)

**Nivel superior:**

| Fase | ms/frame |
|---|---|
| batch (todo `gpu_batch`, ver abajo) | 1,208 |
| flush (`gpu_mb_flush`: sfence + 2 Unmap + bind IA + DrawIndexed) | 0,306 |
| setup | 0,173 |
| index_packets (bulk de índices) | 0,039 |
| consts (bulk de constantes) | 0,034 |
| inline | 0,007 |
| **Suma medida** | **≈ 1,77** de un walk de ≈ 3,8 |

**Dentro de batch:**

| Subfase | ms/frame |
|---|---|
| raw (copia de vértices al anillo, expansión de índices, cpool) | 0,509 |
| stages | 0,190 |
| targets | 0,060 |
| submit (blend, depth, PS, pipeline) | 0,058 |
| tex | 0,041 |
| vpconst, fetch, transform, index_map (camino de CPU; solo con HUD a 16:9) | 0 |

El resto del walk (≈ 2 ms) no tiene timer PT. Es el intérprete de métodos y la preparación de cada draw antes de `gpu_batch`; las secciones de clases y muestreo lo reparten.

### Llamadas Direct3D 11 por frame (4:3)

| Categoría | Llamadas | ms |
|---|---|---|
| draw (DrawIndexed / DrawIndexedInstanced) | 313 | 0,010 |
| Map NO_OVERWRITE | 623,6 | 0,044 |
| Map DISCARD (anillo que da la vuelta) | 0,4 | 0,044 |
| Unmap | 624 | 0,099 |
| UpdateSubresource (constantes de píxel) | 36 | 0,012 |
| bind de recursos (SRV, sampler, CB) | 593 | 0,033 |
| bind de estado | 88 | 0,005 |
| bind de shaders / layout | 12 | 0,002 |
| present | 1 | 0,090 |
| **Total** | **2.297** | **0,351** |

- La API de D3D11 cuesta ≈ 9 % del walk según el wrapper.
- El muestreo, que también cuenta el trabajo diferido dentro del driver, da ≈ 11 %: `d3d11` + `nvwgf2umx` ≈ 0,46 ms/frame. Sale casi todo de Map/Unmap (`pc_map` y `gpu_mb_flush`) y de `gpu_bind_stages`.
- **No es el cuello de botella.** Migrar a D3D12 solo por la API no recuperaría más que una parte de ese 11 %; ver `DX12_FEASIBILITY.md`.

### Clases de método (inclusivo, `--classes`)

| Clase | Llamadas/frame | ms/frame | ns/llamada |
|---|---|---|---|
| END (0x17FC=0): todo el draw | 1.900 | 1,75–2,10 | 920–1.105 |
| vertex arrays 0x1720-0x179F | 20.848 | 0,94–1,12 | 45–54 |
| textura 0x1B00-0x1BFF (incluye flush) | 545 | 0,29–0,35 | 535–640 |
| BEGIN | 1.900 | 0,12–0,14 | 64–73 |
| carga de constantes (método suelto) | 1.701 | 0,11 | 65 |
| otros estados | 119 | 0,08–0,09 | 710–760 |
| stream de constantes (bulk) | 1.689 llamadas | 0,07–0,08 | — |
| stream de índices (bulk) | 1.378 llamadas | 0,07–0,08 | — |
| keep list (note, scanout, flip + present) | 10 | 0,135–0,157 | — |

**El coste base por método interpretado es ≈ 40–55 ns.**

Las 20.848 escrituras de vertex arrays por frame son en parte un artefacto del frame sintético: escribe los 16 offsets y los 16 formatos en cada draw. El D3D del XDK escribe los 16 formatos al cambiar de vertex shader y los offsets de los streams activos al cambiar de stream source. Aun así, cada escritura de offset llama a `dma_resolve`, que hace dos llamadas externas por método.

### Dónde está el tiempo (muestreo de pila, `perf.exe` /O2, `perf_hw_4x3_sample_o2.txt`)

**Por módulo:** renderer 85 %, driver NVIDIA 7,8 %, d3d11 3,6 %, ntdll 3,3 % (el SRW lock propio de blockres).

**Tiempo propio, top:**

| Función | % | ms | Qué es |
|---|---|---|---|
| `tt_pb_exec_method` | 8,2 % | 0,33 | intérprete: prólogo y switch |
| `sw3d_method` | 6,3 % | 0,25 | intérprete: espejo `s_ffr` y cadena de ifs por método |
| `gpu_batch_raw` | 5,7 % | 0,23 | construcción del lote |
| `walk_segment` | 4,4 % | 0,18 | walker (el del juego es equivalente) |
| `pb_note_change1` | 4,2 % | 0,17 | clasificación de cambios de estado por método |
| `gpu_batch` | 3,6 % | 0,15 | comprobaciones previas a raw |
| `blockres_snapshot_copy_wc` | 3,5 % | 0,14 | copia WC de vértices al anillo (necesaria) |
| `sw3d_batch` | 3,2 % | 0,13 | |
| `dma_resolve` | 2,8 % | 0,11 | 86 % desde offsets de vertex arrays |
| `gpu_bind_stages` | 2,7 % (7,3 % inclusivo) | 0,11 | 311 juegos de etapas creados por frame |
| `draw_primitive` | 2,6 % | | |
| `gpu_expand_indices` | 2,6 % | | strips, fans y quads a lista |
| `raster_batch_impl` | 2,1 % | | |
| `memcmp` | 2,0 % | | |
| `hwvp_lookup` | 1,8 % | | |
| SRW lock acquire + release | 3,3 % | | `blockres_snapshot_begin` / `end_enter`: 2 por draw |
| `draw_index_range` | 1,8 % | | |
| `rt_copy` | 1,7 % | | |
| `note_texture_use` | 1,4 % | | |

**En pila (inclusivo):** `tt_pb_exec_method` 89 %, `draw_primitive` 58 %, `raster_batch_impl` 53 %, `sw3d_batch` 51 %, `gpu_batch` 43 %, `gpu_batch_raw` 33 %, `gpu_bind_stages` 7,3 %, `gpu_mb_begin` 6,9 %, `gpu_mb_flush` 6,0 %.

### Conclusión: dónde está el coste

1. **Intérprete de métodos ≈ 25 % del walk** (≈ 1 ms en este frame): `tt_pb_exec_method`, `sw3d_method`, `pb_note_change1`, `dma_resolve`, walker.
   - Cada método atraviesa varias comprobaciones antes del switch.
   - `sw3d_method` evalúa ≈ 25 rangos para cada método que al final no maneja (vertex arrays, texturas, BEGIN/END...).
2. **Construcción por draw ≈ 1 µs por END** (≈ 1,8–2 ms/frame):
   - de `draw_primitive` a `raster_batch_impl`, `sw3d_batch`, `gpu_batch` y `gpu_batch_raw`;
   - incluye rangos de índices, búsqueda del programa, layout, copia de vértices, expansión de índices, constantes del pool y el snapshot de blockres con 2 locks.
3. **Driver / API ≈ 0,35–0,46 ms**: 2 Map + 2 Unmap por envío (anillo de vértices y anillo de índices) y unas 2 llamadas de bind por envío.
4. **Fusión:**
   - 1.900 draws se convierten en 312 envíos.
   - Lo que corta la fusión es el cambio de textura (`1B00`: 265 flush/frame) y el cambio de combiner/estado (`0304`: 36/frame).
   - Ningún draw deja de fusionarse por layout, stride, pool o capacidad (`nojoin` = solo `empty`, el primero de cada lote).
   - Fusionar a través de cambios de textura exigiría arrays de texturas o bindless: no es un cambio pequeño. Pendiente de diseño (ver `DX12_FEASIBILITY.md`).
5. **HUD a 16:9 en juego:** ≈ 2 µs por quad en el camino de CPU (transform + bounds + HUD panorámico).

## 3. Motivos de flush y de no fusión (por frame, 4:3)

- **flush por método: 305.**
  - `1B00` (offset de textura): 265.
  - `0304` (estado de blend / combiner en el frame sintético): 36.
  - `1EA0` (inicio de programa): 2.
- **flush por note** (kickoff / keep list): 7.
- **nojoin:** solo `empty` (312: el primer draw tras cada flush). Ninguno por vp, layout, stride, absent, pooled, acción, estado, constante ni capacidad.
- **Camino antiguo:**
  - 0 a 4:3;
  - a 16:9 en juego, 300/frame por `hud` (`gpu_wide_hud` + programa ≤ 3 instrucciones).

## 4. Limitaciones y diferencia con L05_7

- **El frame sintético cuesta ≈ 3,8–4,4 ms, frente a ≈ 10 ms de walk + pre-render en L05_7.** Lo que el harness no reproduce:
  - la mezcla real de métodos del D3D del XDK (render states, texture stages, combiners por draw);
  - el número real de vértices y su tamaño;
  - texturas reales (comprobación por tick `texc_sum`, decodificación DXT y swizzle al cambiar);
  - render targets intermedios y copias de superficie;
  - los snapshots de blockres con un productor vivo (aquí `s_snapshot_reading` nunca se activa, porque GET no avanza).
- El walker emulado no lee el pushbuffer de memoria del invitado ni sigue JUMP/CALL; el bucle de `nv2a_pb_scan.c` no está medido.
- **Reproducir el frame real exige una captura `RECOMP_CAPTURE` del juego. Bloqueado: hay que ejecutar el juego.** El formato ya existe (`cap_state` + regiones + métodos). Un modo `--replay` del harness necesitaría la disposición de memoria de 4 GB del runtime (RAM en VA 0, ventana contigua en 0x80000000, apertura en 0xFD000000). Queda como trabajo pendiente.
- Una ejecución WARP no mide el renderer: `Map(DISCARD)` espera a la rasterización por CPU (40 ms por frame en la vuelta del anillo). Sirve para comprobar que el camino funciona sin hardware.

## 5. Cómo repetirlo

```
tests\perf_offline\run_all.cmd            (hardware y WARP, 4:3 y 16:9)
tests\perf_offline\run_all.cmd --full     (+ RECOMP_PERFRT=0, sin bulk, --classes)
tests\perf_offline\.build\perf.exe hardware --frames 200 --warm 20 --classes
tests\perf_offline\.build\perf_prof.exe hardware --frames 80 --warm 10 --sample --walk-ms 4.0
```

Registros en `work/offline_audit/logs/perf_*.txt`. Cada ejecución termina en una línea `RESULT ...` para comparar.
