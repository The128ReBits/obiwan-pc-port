# Cambios de la auditoría offline

Fecha: 2026-12-06 (cambios 1-6) y 2026-12-07 (0.5.0: cambios 7-10 y `RECOMP_DIAG`). Árbol: `work/xboxrecomp-claude-completo9`.

## Cómo se valida cada cambio

**Equivalencia de salida.** Cada optimización va detrás de un switch `RECOMP_FIX_<NOMBRE>`. Está activada por defecto y con `=0` vuelve al código anterior. El harness `tests/perf_offline/perf.exe --digest` saca, por frame, hashes FNV-1a de:
- la imagen presentada (se lee el backbuffer antes de `Present`);
- los argumentos de cada draw;
- el contenido de cada `UpdateSubresource` de buffer (constantes);
- el estado decodificado: `s_3d`, `s_ffr`, la generación FF, los campos de `s_gpu` y, desde el cambio 2, también los vertex arrays (`s_gpu.attr`), el seguimiento de cambios entre draws (`s_mlast`, `s_mseen`, `s_chg`, `s_grp`, `s_grp_su`) y el estado de constantes del VP (`s_vpc_dirty`, `s_vp_gen`);
- el número de llamadas D3D11 por categoría.

`run_all.cmd` compara la línea `DIGESTS` con el switch a 0 y a 1, en WARP y en hardware, a 4:3 y a 16:9. Si cualquiera de los hashes no coincide, falla.

**El digest es determinista y detecta fallos:**
- Dos ejecuciones iguales dan los mismos hashes.
- `offline_audit/tools/mutate.py` mete a propósito un fallo en cada cambio y comprueba que el digest lo ve:
  1. cambia una línea concreta del renderer;
  2. compila un `perf_mut.exe` aparte con las mismas opciones;
  3. restaura el archivo y comprueba su SHA-256;
  4. compara los hashes con los del `perf.exe` normal.

  Las 11 mutaciones se detectan (`logs/mutation_050.txt`; las 5 primeras, también en `logs/mutation_digest.txt`). Para los cambios 7-10 el digest no basta (el frame sintético no pasa por todos sus bordes), así que `mutate.py` mira también `--selftest-opt` y `--cases`:

| Mutación | Qué rompe | Lo detecta |
|---|---|---|
| `sw3d_skip_before_ffr` | cambio 1: el atajo salta también la copia en `s_ffr` | `state` |
| `vtx_no_resolve` | cambio 2: el offset no pasa por `dma_resolve` | `image`, `state` y 60 casos en FAIL/WARN (en la primera tanda, sin casos, el harness se caía con 0xC0000005) |
| `vtx_no_note` | cambio 2: no se llama a `pb_note_change1` (sin flush ni `s_mlast`) | `state` |
| `vtx_stride` | cambio 2: stride decodificado con +4 | `image`, `draws`, `state`, `calls` y 61 casos en FAIL/WARN |
| `vtx_no_ffr` | cambio 2: no se copia el valor a `s_ffr` | `state` |
| `vp_gen_no_bump` | cambio 7: una escritura de programa no sube la generación | selftest |
| `texuse_probe` | cambio 8: inserción y búsqueda sondean distinto | selftest |
| `expand_strip_order` | cambio 9: orden del triángulo impar de un strip | selftest |
| `expand_strip_tail` | cambio 9: se pierde el triángulo final de un strip impar | selftest |
| `hwvp_memo_wgen` | cambio 10: la memoria no compara la generación | selftest |
| `hwvp_memo_packed` | cambio 10: la memoria no compara las entradas empaquetadas | selftest |

**Velocidad.** `offline_audit/tools/ab.py` alterna el ejecutable base y el nuevo, N veces cada uno, y compara medianas. Se mide en hardware a 4:3, con 200 frames y 20 de calentamiento.

**Tests.** `tests/jinha5h/run_all.cmd` (incluye `tests/blockres`) y `tests/perf_offline/run_all.cmd`.

---

## 1. `sw3d_method`: recordar los métodos que no son suyos

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_sw3d.inc` |
| Función | `sw3d_method` |
| Switch | `RECOMP_FIX_WALK_SW3D_SKIP` (por defecto activo; `=0` vuelve al recorrido completo) |

**Motivo**
- Todo método del subcanal 0 que no es una constante ni un índice pasa por `sw3d_method`. Eso incluye los offsets y formatos de vertex arrays (0x1720-0x179F, unas 20.800 llamadas por frame), BEGIN_END y las texturas.
- Cuando el método no es suyo, recorre unas 25 comparaciones de rango y un `switch` antes de llegar a `default: return 0`.
- En el perfil por muestreo, `sw3d_method` tenía un 6,3 % del tiempo propio del walk.

**Cambio**
- Una tabla `not_mine[0x800]` se marca cuando un método alineado menor de 0x2000 llega a `default:`.
- La siguiente vez, ese método sale nada más actualizar `s_ffr` y la generación FF. Esas dos actualizaciones siguen haciéndose siempre.

**Por qué es seguro**
- Todas las condiciones entre la actualización de `s_ffr` y `default:` dependen solo de `method`, y `default:` no tiene efectos.
- Un método que devuelve 0 desde su propio `case` nunca se marca. El único es 0x020C (`s_zeta_pitch`).

**Antes / después** (7 ejecuciones alternas de cada uno; `logs/ab_sw3d_skip.txt`)

| | walk mediana | mínimo – máximo |
|---|---|---|
| Base | 3,867 ms | 3,768 – 3,966 |
| Con el cambio | 3,517 ms | 3,437 – 3,683 |

La diferencia es **−0,350 ms (−9,1 %)** y los rangos no se solapan. Los contadores son idénticos: 2.297 llamadas D3D, 313 draws, 312 envíos y 1.588 fusiones.

**Tests**
- Digest idéntico con el switch a 0 y a 1, en WARP y en hardware, a 4:3 y a 16:9 (`logs/perf_run_all_sw3dskip.txt`).
- jinha5h + blockres: 83 PASS, 0 FAIL (`logs/tests_jinha5h_sw3dskip.txt`). Estos tests compilan con `xbox_RecompFix` devolviendo 0, así que cubren el camino anterior. El nuevo lo cubre el digest.

**Riesgos**
- Si alguien añade a `sw3d_method` un caso que dependa de algo más que el método (de `param` o de otro estado) entre la actualización de `s_ffr` y `default:`, la tabla podría saltárselo. Hay un comentario en el código que lo advierte.
- Con `=0` vuelve exactamente al comportamiento anterior.

---

## 2. Vertex arrays: atajo en `nv2a_pb_exec_method`

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_pb_exec.c` |
| Función | `nv2a_pb_exec_method` (compilada como `tt_pb_exec_method`), justo después del atajo `WALK_INDEX` |
| Switch | `RECOMP_FIX_WALK_VTX_ARRAYS` (por defecto activo; `=0` vuelve al recorrido completo) |

**Motivo**
- Después de las constantes, los métodos más frecuentes son los offsets y formatos de vertex arrays (0x1720-0x179F): unos 11 por draw.
- Con el cambio 1 aplicado, cada uno sigue pasando por todo esto:
  1. `pb_note_change1`;
  2. los tests de blit y subcanal;
  3. la copia en `s_ffr` dentro de `sw3d_method`;
  4. el `switch` grande;
  5. el test del rango de texturas en su `default:`;
  6. y por fin, resolver el offset o decodificar el formato.

**Cambio**
- Para el subcanal 0 y un método alineado de ese rango se hacen solo los pasos útiles, en el mismo orden:
  1. `pb_note_change1` y, si lo pide, `gpu_mb_flush`;
  2. la copia en `s_ffr`;
  3. `dma_resolve` del offset, o la decodificación del formato (type, size y stride).
- `pb_note_change1` solo se llama cuando el valor difiere del último visto (`s_mlast`/`s_mseen`). Si el valor ya se había visto, esa función no hace nada para estos métodos.

**Por qué es seguro**
- Ninguno de estos métodos está en `ff_dirty`, así que no tocan la generación FF.
- Ningún otro `case` del `switch` ni rango de `sw3d_method` los trata.
- Salida idéntica con el switch a 0 y a 1. Lo comprueba el digest, que ahora incluye `s_gpu.attr`, `s_mlast` y `s_mseen`.

**Antes / después** (7 ejecuciones alternas de cada uno, en hardware a 4:3; `logs/ab_vtx_arrays.txt`). Se compara con el binario que solo tiene el cambio 1.

| | walk mediana | mínimo – máximo |
|---|---|---|
| Solo cambio 1 | 3,416 ms | 3,311 – 3,462 |
| Cambios 1 + 2 | 3,094 ms | 3,058 – 3,202 |

- La diferencia es **−0,322 ms (−9,4 %)** y los rangos no se solapan.
- Los contadores son idénticos: 2.297 llamadas D3D, 313 draws, 312 envíos y 1.588 fusiones.
- Una primera medición más corta dio −0,219 ms (−6,6 %).
- Los cambios 1 y 2 juntos, contra la base: de unos 3,87 ms a unos 3,09 ms de walk por frame, en el frame sintético de 1.900 draws. Las medianas son de sesiones distintas, así que es una estimación.

**Tests**
- Digest idéntico con el switch a 0 y a 1, en WARP y en hardware, a 4:3 y a 16:9: 8 líneas PASS, 4 por switch (`logs/perf_run_all_vtxarrays.txt`).
- Las 4 mutaciones del cambio 2 se detectan (tabla de arriba).
- jinha5h + blockres: 83 PASS, 0 FAIL (`logs/tests_jinha5h_vtxarrays.txt`). Como en el cambio 1, estos tests compilan con `xbox_RecompFix` a 0 y cubren el camino anterior.

**Riesgos**
- Si alguien añade un tratamiento nuevo para 0x1720-0x179F en `sw3d_method` o en el `switch`, el atajo se lo saltaría. Hay un comentario en el código que lo advierte.
- Con `=0` vuelve exactamente al comportamiento anterior.

---

Los cambios 3 a 6 no buscan velocidad: arreglan cierres y errores de imagen que el harness ha encontrado
provocando fallos. Para cada uno, `run_all.cmd` comprueba dos cosas: que con el switch a 0 el fallo vuelve a
aparecer (así el test demuestra el arreglo, no solo que el harness sobrevive) y que con el switch a 1 no aparece.

## 3. Superficies fuera de la RAM y de la ventana contigua

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_d3d11.inc` |
| Función | `gpu_surface_copy_room` (la usan `gpu_surface_copy_fits` y, a través de ella, la subida, el checksum y el readback de superficies) |
| Switch | `RECOMP_FIX_GPU_SURFACE_MAPPED` (por defecto activo; `=0` vuelve a no comprobar fuera de la ventana) |

**Motivo**
- `GPU_SURFACE_BOUNDS` (Codex, tarea 11) solo comprobaba las superficies con base dentro de la ventana contigua de 64 MB.
- Una base en el hueco entre el último espejo de RAM y la ventana, o por encima de la ventana, no se comprobaba.
- En Windows esas direcciones del host están libres o pertenecen a otras reservas:
  - `UpdateSubresource` leía de memoria sin mapear y se caía con 0xC0000005 en `gsurf_upload`, en el primer bind;
  - un readback habría escrito en lo que hubiera allí.

**Cambio**
- Fuera de la ventana se aplica la regla que ya usan texturas, vértices y blits (`tt_guest_span_valid`): solo se copia si la base está en la RAM, desde 0x1000 hasta su tamaño mapeado (`xbox_GetMemorySize()`, como mucho hasta la ventana). Por encima de la ventana no se copia nada.
- Dentro de la ventana sigue igual que antes (`GPU_SURFACE_BOUNDS`).

**Antes / después**
- `perf.exe warp --cases o_surface_gap` con `=0`: sale con 0xC0000005 (`-1073741819`). Con `=1`: PASS.
- `o_surface_above`: igual.
- Sin coste medible: el switch se lee una vez y la comprobación solo se hace con bases fuera de la ventana.

**Tests**
- Casos `o_surface_gap` y `o_surface_above`: PASS en WARP y en hardware (`logs/cases_warp.txt`, `logs/cases_hw.txt`).
- `run_all.cmd` `:mapped_off` exige el fallo con `=0`.
- Digest idéntico con el switch a 0 y a 1, en WARP y en hardware, a 4:3 y a 16:9. El frame sintético no tiene superficies fuera, así que esto demuestra que el cambio no toca el camino normal.

**Riesgos**
- Las superficies del juego son offsets físicos dentro de la RAM, así que solo afecta a offsets erróneos.
- No se ha demostrado que este sea el origen de los cierres históricos de `SA_05`/`L05_7` en `0x84010000`: esos los cubre `GPU_SURFACE_BOUNDS`.

## 4. Comprobar los objetos básicos al crear el renderer

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_d3d11.inc` |
| Función | `gpu_init` |
| Switch | `RECOMP_FIX_GPU_INIT_CHECK` (por defecto activo; `=0` vuelve a no comprobar) |

**Motivo**
- `gpu_init` creaba sin comprobar el resultado los shaders y constant buffers que usan todos los clears, draws y presents.
- Si fallaba un `Create*` (falta de memoria de vídeo, reset del driver al arrancar), el renderer seguía activo con un objeto a NULL:
  - el primer clear pasaba el constant buffer nulo a `UpdateSubresource`, lo que da un access violation dentro de `d3d11.dll`;
  - otros fallos dejaban el renderer dibujando mal.

**Cambio**
- Antes de dar el renderer por listo, se comprueban los 12 objetos básicos: `g_vs`, `g_il`, `g_ps`, `g_vs_quad`, `g_ps_clear`, `g_vs_present`, `g_ps_present`, `g_ps_copy`, `g_cb_vs`, `g_cb_ps`, `g_cb_cl` y `g_cb_post`.
- Si falta cualquiera, `gpu_init` devuelve 0 y entra el renderer software, igual que cuando un shader no compila. El log lo dice: «could not make the renderer's shaders or buffers (#n)».

**Antes / después** (fallo provocado en el `Create*` número N, N = 1..24; `logs/init_check_ab.txt`)

| N | `=0` (antes) | `=1` (ahora) |
|---|---|---|
| 20, 21, 22 | **se cae** (rc 139) en WARP y en HW | software |
| 6 | imagen errónea en WARP (negro en vez de amarillo); software en HW | software |
| 7, 23 | **imagen errónea** en WARP y en HW | software |
| 1, 3, 4, 5, 10 | se recupera | software |
| 2 | software | software |
| resto | se recupera | se recupera |

- Sin coste por frame: la comprobación se hace una sola vez, al arrancar.

**Tests**
- Barrido `--fail-sweep create`, en WARP y en hardware. Cada uno de los 64 `Create*` del escenario falla por turno de dos formas: solo esa llamada (`N`), o esa y todas las siguientes (`N+`). Son 128 ejecuciones por dispositivo: 93 se recuperan y 35 pasan a software. **0 caídas, 0 cuelgues, 0 imágenes erróneas** (`logs/sweep_*_create.txt`).
- Los barridos de `Map` (88 puntos) y de reservas propias (27 puntos) se recuperan siempre.

**Riesgos**
- Es más conservador: 5 puntos que antes se recuperaban (N = 1, 3, 4, 5 y 10) ahora pasan a software. Van más lentos, pero no se caen ni dibujan mal.
- Con `=0` vuelve exactamente al comportamiento anterior.

## 5. Aviso en el log cuando se descarta un lote de puntos o líneas

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_pb_exec.c` |
| Función | `nv2a_pb_exec_method`, rama de fin de lote (`BEGIN_END` a 0) |
| Switch | ninguno: solo escribe en el log |

**Motivo**
- Ni D3D11 ni el raster software dibujan puntos ni líneas (`NV_PRIM` 1-4): el lote se descarta sin decir nada.
- Los casos `l_*` y `p_*` del harness lo confirman en WARP y en hardware.
- No se sabe si el juego los usa.

**Cambio**
- La primera vez que llega un lote de puntos o de líneas, el log lo dice una sola vez por tipo: «[NV2A] a points batch not drawn: points and lines are not implemented».
- Una sesión de juego dirá así si hace falta implementarlos.

**Antes / después**
- Sin cambios en la imagen ni en los draws: el digest no cambia.
- Coste: una comparación por lote.

**Riesgos**: ninguno. Es solo diagnóstico.

## 6. Tras perder la GPU, el fotograma software va a la ventana

| | |
|---|---|
| Archivo | `src/kernel/nv2a_gpu_tt.c` |
| Función | `nv2a_gpu_tt_present` |
| Switch | `RECOMP_FIX_GPU_LOST_WINDOW` (por defecto activo; `=0` vuelve al camino anterior) |

**Motivo**
- Cuando `Present` falla con DEVICE_REMOVED/RESET, `gpu_present` pone `s_gpu_mode = 0` y la emulación pasa al renderer software. Las comprobaciones de píxeles ya pasaban.
- Pero `nv2a_gpu_tt_active()` decide una sola vez, así que cada flip seguía llegando a `nv2a_gpu_tt_present`. Allí pasaba esto:
  - `gpu_present` seguía dibujando y presentando sobre el dispositivo perdido y repetía «graphics device lost» en el log en cada frame;
  - el fotograma que dibujaba el renderer software no llegaba a la ventana en el flip. El traspaso de v0.16 en FLIP_STALL solo actúa si este renderer está apagado, y `fb_present.c`, que ya no estaba en modo GPU, volvía a leer por su cuenta la dirección de `AvSetDisplayMode`, sin seguir los flips.

**Cambio**
- Con `s_gpu_mode == 0`, `nv2a_gpu_tt_present` entrega el fotograma terminado a la ventana (`xbox_FramebufferWindowSet` + `xbox_FramebufferWindowPresent`, con la base y el pitch de la superficie) y vuelve.
- Es lo mismo que hace el flip propio del ejecutor TT cuando no hay dispositivo.

**Antes / después** (`perf.exe <dev> --lose-device`; `logs/lose_window_{off,on}_{warp,hardware}.txt`)

| | `=0` (antes) | `=1` (ahora) |
|---|---|---|
| Draws D3D11 después de la pérdida | 4 | 0 |
| `Present` sobre el dispositivo perdido | 4 | 0 |
| Fotogramas entregados a la ventana | 0 | 4 (2 por frame; base 0x80100000, pitch 2560) |
| Líneas «graphics device lost» | una por frame | una |
| Píxeles del renderer software | correctos | correctos |

- Mismo resultado en WARP y en RTX 5070 Ti.
- Coste: una comparación por flip.

**Tests**
- `--lose-device` en WARP y en hardware: PASS, incluidas las nuevas comprobaciones (entregas a la ventana, 0 draws y 0 `Present` tras la pérdida).
- `run_all.cmd` `:lost_window_off` exige que con `=0` se pierdan los fotogramas.
- jinha5h + blockres: 83 PASS (`logs/tests_jinha5h_lostwindow.txt`).

**Riesgos**
- No se ha probado con una pérdida real del driver (TDR) en partida.
- La ventana usa el pitch de la superficie, sin AA: el renderer software del ejecutor TT no tiene AA.
- Con `=0` vuelve exactamente al comportamiento anterior.

---

## 0.5.0: cuatro optimizaciones del trabajo por draw

Fecha: 2026-12-07. La sonda DX12 (`DX12_FEASIBILITY.md`) midió que la API D3D11 es solo un 9-11 % del walk; el resto es CPU nuestra por draw. El perfil por muestreo (`PERF_PROFILE.md`, «Dónde está el tiempo») tenía cuatro puntos calientes pequeños y aislables: `gpu_expand_indices` 2,6 %, `memcmp` 2,0 % (casi todo de `vp_decode`), `hwvp_lookup` 1,8 % y `note_texture_use` 1,4 %. Juntos, ≈ 7,8 % del tiempo propio del walk. Los cambios 7-10 van a por ellos.

**Cómo se comprueban, además del digest:**
- `perf.exe warp --selftest-opt` compara cada camino rápido con el código al que sustituye, con entradas aleatorias (semilla fija), y falla a la primera diferencia. Salida: `SELFTEST PASS: expand 2040 cases, texture lookups 400000, program steps 30000, program lookups 80000 (512 programs), failures 0` (`logs/selftest_opt_050.txt`).
- `perf.exe warp --bench-opt` mide cada función nueva frente a la antigua, aislada, en ns por llamada (`logs/bench_opt_050.txt`).
- `run_all.cmd` compara el digest con cada switch a 0 y a 1 (WARP y hardware, 4:3 y 16:9).
- `mutate.py` mete un fallo en cada camino nuevo y comprueba que lo ve el digest, el selftest o los casos (tabla de mutaciones, más abajo).

Se probó también un quinto cambio, `INDEX_RANGE_SIMD` (mínimo y máximo de índices con SSE2 en `draw_index_range`). El micro-bench dio 0,18-0,66× (más lento: las listas reales son cortas y la reducción horizontal cuesta más que el bucle). Se quitó; queda un comentario en `draw_index_range` para no repetirlo.

## 7. `vp_decode`: no comparar el programa si no se ha escrito

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_sw3d.inc` |
| Función | `vp_decode` y `sw3d_method` (escritura de palabras de programa) |
| Switch | `RECOMP_FIX_VP_DECODE_GEN` (por defecto activo; `=0` compara en cada draw) |

**Motivo**
- Cada draw comparaba con `memcmp` el programa decodificado palabra por palabra con `s_3d.prog` (hasta 136 instrucciones × 16 bytes), aunque casi ningún draw carga un programa.

**Cambio**
- `s_vp_prog_wgen` (uint64) sube cuando una escritura de programa cambia de verdad una palabra (`s_3d.prog[slot][word] != param`).
- `s_vpd_wgen` guarda ese valor cuando el programa se decodificó o coincidió por última vez.
- Si el inicio y la longitud son los mismos y `s_vpd_wgen == s_vp_prog_wgen`, `vp_decode` sale sin comparar.

**Por qué es seguro**
- Si ninguna palabra ha cambiado desde la última coincidencia, el `memcmp` daría igual seguro. Cualquier escritura que cambie una palabra sube la generación y vuelve a la comparación completa.
- Un contador de 64 bits no da la vuelta.

**Antes / después** (micro-bench, ns por draw)

| Programa | Antes | Ahora | |
|---|---|---|---|
| 4 instrucciones | 5,0 | 2,0 | 2,5× |
| 16 instrucciones | 10,7 | 2,0 | 5,3× |
| 64 instrucciones | 27,7 | 2,0 | 14,0× |

**Tests**: selftest (30.000 pasos aleatorios de escritura y decodificación, comparados con el camino `=0`); digest igual a 0 y a 1; mutación `vp_gen_no_bump` detectada.

**Riesgos**: si alguien añade otra forma de escribir `s_3d.prog` sin pasar por `sw3d_method`, tendría que subir también `s_vp_prog_wgen`. Hay un comentario junto a la variable.

## 8. `note_texture_use`: índice hash en lugar de búsqueda lineal

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_pb_exec.c` |
| Función | `note_texture_use` (nuevas `tex_use_find_indexed`, `tex_use_index_add`) |
| Switch | `RECOMP_FIX_TEX_USE_INDEX` (por defecto activo; `=0` vuelve a la búsqueda lineal) |

**Motivo**
- Cada lote con textura buscaba su textura en `s_tex_use` desde el principio. A partir de 64 texturas vistas (pronto en cualquier nivel), una textura que no está se comparaba con las 64 entradas en cada lote.

**Cambio**
- Un índice de direccionamiento abierto de 256 huecos (4 veces la tabla), con sondeo lineal, apunta a las entradas.
- Las entradas son únicas y nunca se borran, así que el índice nunca necesita borrar ni rehacerse.

**Por qué es seguro**: encuentra la misma entrada, o la misma ausencia, que la búsqueda lineal. El selftest lo comprueba en 400.000 búsquedas con tablas llenas, medio llenas y con fallos.

**Antes / después** (micro-bench, ns por búsqueda)

| Caso | Antes | Ahora | |
|---|---|---|---|
| 8 entradas | 3,9 | 1,4 | 2,9× |
| 64 entradas | 32,0 | 1,5 | 21,7× |
| 64 entradas, textura que no está | 40,3 | 1,4 | 29,0× |

**Tests**: selftest; digest igual a 0 y a 1; mutación `texuse_probe` (inserción y búsqueda con sondeos distintos) detectada.

**Riesgos**: ninguno conocido. La tabla tiene como máximo 64 entradas, así que el índice nunca se llena.

## 9. Expansión de índices con SSE2

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_d3d11.inc` |
| Función | `gpu_expand_indices` (nueva `gpu_expand_indices_simd`) |
| Switch | `RECOMP_FIX_EXPAND_SIMD` (por defecto activo; `=0` usa los bucles escalares) |

**Motivo**
- D3D11 no dibuja quads ni quad strips, y los strips se fusionan entre draws como listas. Cada índice de un strip, quad o quad strip se convertía a lista de uno en uno.

**Cambio**
- Cada paso lee 4 índices, les suma el desplazamiento y escribe los mismos 6 que el bucle escalar: un shuffle para los 4 primeros y otro para los 2 últimos.
- Strip: `a b c`, `c b d`. Quads: `a b c`, `a c d`. Quad strip: `a b d`, `a d c`. El triángulo suelto del final de un strip impar se escribe aparte.
- Fans y polígonos siguen con el bucle escalar.

**Por qué es seguro**: el buffer de índices sale idéntico. El selftest compara 2.040 casos (las tres primitivas, todas las longitudes de 0 a 679 y desplazamientos aleatorios) byte a byte con el bucle escalar.

**Antes / después** (micro-bench, ns por draw)

| Caso | 4 índices | 64 índices | 4.096 índices |
|---|---|---|---|
| Strip | 4,0 → 1,5 (2,7×) | 118,4 → 19,0 (6,2×) | 7.959,7 → 1.088,2 (7,3×) |
| Quads | 2,3 → 1,6 (1,4×) | 24,1 → 8,5 (2,8×) | 1.545,4 → 531,8 (2,9×) |
| Quad strip | 2,3 → 1,3 (1,8×) | 48,2 → 16,8 (2,9×) | 3.132,3 → 1.077,7 (2,9×) |

**Tests**: selftest; digest igual a 0 y a 1; mutaciones `expand_strip_order` (orden del triángulo impar) y `expand_strip_tail` (triángulo final perdido) detectadas.

**Riesgos**: lee 4 índices con `_mm_loadu_si128` solo mientras `i + 3 < n`, así que no lee fuera de `s_gpu.idx`. El destino ya tenía sitio para la expansión completa.

## 10. `hwvp_find`: recordar el programa al alternar entre varios

| | |
|---|---|
| Archivo | `src/kernel/gpu_tt/kernel/nv2a_d3d11_vp.inc` |
| Función | `hwvp_find` (nuevas `hwvp_memo_slot`, `hwvp_memo_put`) |
| Switch | `RECOMP_FIX_HWVP_MEMO` (por defecto activo; `=0` hashea y busca en cada cambio) |

**Motivo**
- El atajo de 1.9.5 solo cubre «el mismo programa que el draw anterior». Cuando el juego alterna entre programas ya cargados (A, B, A…), cada cambio hasheaba el programa entero y recorría la tabla de shaders comparando palabra a palabra.

**Cambio**
- Una memoria de 64 huecos, indexada por (inicio, `s_vpd_wgen`, entradas empaquetadas), guarda la entrada encontrada o creada.
- Antes de hashear, si el hueco coincide en las cuatro cosas (generación, inicio, longitud, entradas), se devuelve su entrada.

**Por qué es seguro**
- El programa decodificado queda fijado por dónde empieza y por `s_vpd_wgen` (cambio 7): si la generación es la misma, ninguna palabra ha cambiado.
- Las entradas de la tabla de shaders nunca se liberan, así que el puntero guardado no caduca.
- Un programa que `RECOMP_HWVP_DENY` deja en la CPU nunca se recuerda, y si la tabla está llena se sigue devolviendo NULL como antes.

**Antes / después** (micro-bench, ns por cambio de programa de 16 instrucciones)

| Programas en la tabla | Antes | Ahora | |
|---|---|---|---|
| 8 | 79,8 | 4,5 | 17,9× |
| 64 | 123,4 | 4,7 | 26,5× |
| 256 | 284,3 | 4,5 | 63,8× |
| 264 (64 instrucciones) | 561,6 | 4,5 | 125,7× |

**Tests**
- Selftest: 80.000 búsquedas con 512 programas, comparadas con hash + búsqueda lineal. Incluye un programa reescrito en su sitio (misma dirección, otra generación) y una cuarta combinación de entradas que cae en el mismo hueco que otra.
- Digest igual a 0 y a 1; mutaciones `hwvp_memo_wgen` y `hwvp_memo_packed` detectadas.

**Riesgos**: depende de que `s_vpd_wgen` cambie con cualquier escritura del programa (mismo requisito que el cambio 7).

## Medida de conjunto de 7-10 (A/B alternado)

`tools/ab_env.py` con `VP_DECODE_GEN,TEX_USE_INDEX,EXPAND_SIMD,HWVP_MEMO`, hardware, 200 fotogramas (20 de calentamiento), 15 ejecuciones por lado (`logs/ab_050_env.txt`):

| | walk mediano | mínimo – máximo |
|---|---|---|
| Apagados | 2,184 ms | 1,795 – 2,694 |
| Encendidos | 2,101 ms | 1,766 – 2,977 |

- **−0,083 ms (−3,8 %)**, pero los rangos se solapan: la mejora está dentro del ruido de una ejecución a otra. No se debe citar como cifra firme.
- Contadores idénticos en los dos lados: 2.297 llamadas D3D11, 313 draws, 312 envíos, 1.588 fusionados.
- Lo que sí es firme es el micro-bench de cada función (2,5× a 125× según el caso). En el frame sintético esas funciones pesaban ≈ 7,8 % del walk, así que el techo de la mejora de conjunto en este frame era de ese orden. En niveles con más strips, más texturas o más cambios de programa el efecto debería ser mayor, pero eso no se ha medido en partida.

## 0.5.0: diagnóstico de partida (`RECOMP_DIAG`) e informe de sesión

Fecha: 2026-12-07. Todo lo anterior se midió con frames sintéticos. Una partida real con escala 4,5 y MSAA 8x siguió dando los mismos FPS, y los logs de esa partida no decían por qué. Este cambio hace que una partida medida diga qué sujeta los FPS, segundo a segundo, sin adivinar.

**Cómo se activa.** Solo con «Jugar y medir» en el configurador (`RECOMP_MEDIR`, que enciende `RECOMP_DIAG` y `RECOMP_FRAMETIME`), o a mano con `RECOMP_DIAG=1`. **Apagado por defecto**: con `RECOMP_DIAG` sin poner no se crea el hilo, no hay consultas de timestamp y el render no cambia (digest de `perf_offline` idéntico al de antes; ver abajo).

**Qué anota el juego.** Al empezar, una línea `[DIAG-CFG]` (GPU y VRAM, resolución interna, MSAA, anisotropía, escala, aspecto, vsync, tearing, tope que pide el juego, `RECOMP_FRAME_CAP`, ventana, monitor y Hz, swap chain, núcleos, afinidad a un núcleo, DXVK) y otra `[DIAG-ENV]` con las `RECOMP_*` puestas. Después, una línea `[DIAG]` por segundo:

| Campo | Qué es |
|---|---|
| `fps p50 p99 max h33 h50` | FPS y tiempos de frame (ms); frames de más de 33,4 y de 50 ms |
| `walk` | hilo de render recorriendo el pushbuffer y dibujando con D3D11 (incluye el `Present`) |
| `cap pres map vwait comp` | espera del limitador, `Present`, `Map` de búferes dinámicos, hilos de vértices, compilar shaders (ms por frame) |
| `gpu cola` | tiempo de GPU del frame con consultas de timestamp (máximo: cuenta huecos) y frames anteriores sin terminar |
| `juego juego_max render proc sis` | CPU (% de un núcleo, `GetThreadTimes`): hilos del juego, el más ocupado, hilo de render, proceso, máquina |
| `hilos` | los hilos que más gastan, con nombre: los del juego y del port se apuntan al arrancar (`xbox_DiagNameSelf`); el resto, por el módulo donde empezaron |
| `waits vbl gate` | esperas del juego a la GPU, vblanks del juego y ms en la puerta de sincronía, por segundo |
| `vram vram_max` | memoria de vídeo usada y presupuesto (`QueryVideoMemoryInfo`) |

Cada segundo lleva un veredicto (`diag_veredicto.h`, mismo código en el juego, el lanzador y las pruebas): `tope`, `vsync`, `gpu`, `shaders`, `cpu-juego`, `render`, `esperas` o `sin-imagen`. Las reglas están comentadas en la cabecera; el orden importa (una espera a propósito explica todo lo de debajo).

**El informe.** Al cerrar «Jugar y medir», el lanzador escribe `informe-<fecha>.txt` junto al log (`%LOCALAPPDATA%\ObiWanRecomp-dev\logs`), en castellano llano: qué sujeta los FPS y en qué porcentaje del tiempo, qué probar (bajar escala o MSAA solo si la tarjeta es lo que limita; decir que no lo es cuando no lo es), dónde se va el tiempo de un frame, CPU por hilo, VRAM, con qué se dibuja, los segundos más lentos, los tirones más grandes, los frames de más de 100 ms con su causa, y los avisos del log agrupados por etiqueta. **No lleva rutas del PC** (se tapan como `<ruta>`; las rutas de la Xbox `d:\` `z:\` se quedan porque dicen qué archivo era), así que se puede adjuntar en GitHub tal cual.

Los avisos que parecen errores pero salen en toda partida sana se cuentan aparte, sin mezclarlos con los reales. Se sacaron de dos logs reales de esta noche (2026-12-07, leídos en local, no publicados):

| Línea | Veces | Por qué es normal |
|---|---|---|
| `0xC0000034 ... ERROR_FILE_NOT_FOUND` | 25-37 | el juego comprueba archivos opcionales |
| `snapshot\__*_ss` | 24-35 | cachés de pantallas que aún no existen |
| `(disp 2) ... err=80` en `z:\` | 20-111 | crear la caché de sonido cuando ya está de otra partida; luego la abre |
| `z:\ ... ERROR_SHARING_VIOLATION` | 40-46 | refrescar un sonido de la caché que el menú ya tiene abierto; se queda la copia que hay. La caché es por edición (`saves/spain/Cache` tiene las voces españolas, mismo MD5 que la ISO), así que no mezcla idiomas |
| `[FIX] RECOMP_...` | 4-6 | solo dicen que un arreglo está encendido |

Con eso quedan como avisos reales, en un log y en el otro, 6 y 3 `ERROR_PATH_NOT_FOUND` con ruta vacía y el `[VOLTEX] volume format 5551003A not handled` ya conocido.

**Comprobación offline** (`tests/diag_offline`, 100 pruebas, PASS):
- 21 casos de veredicto (cada regla y sus bordes) y el contador de tirones.
- `diag_format` → `diag_parse` ida y vuelta, con hilos, GPU sin medir y las dos líneas de mensaje.
- Tapado de rutas: espacios, `\\.\DISPLAY1` (se queda), UNC, `/c/...`, comillas, rutas de la Xbox (se quedan) y `d:\Users\...` (se tapa).
- Una sesión sintética de 120 s (carga, esperas, CPU, GPU con tirones, avisos, ruido normal, `[GPUSTALL]`, un segundo proceso que solo cambia el pid) y el informe que sale, frase a frase. El informe no puede contener `C:\`, `D:\`, `Users` ni `Games`.
- Informe de un log sin `[DIAG]` y de un log que no existe.
- Con `RECOMP_DIAG=1` en `perf_offline` (hardware), image/draws/uploads/state del digest son idénticos a apagado; solo cambia `calls` (las consultas de timestamp).

**Nota:** un exe nuevo no puede crear archivos dentro de Documentos si está activo el acceso controlado a carpetas de Windows (`_wfopen_s` da errno 2). Por eso las pruebas escriben en `%TEMP%\obiwan_diag_offline` y el lanzador en `%LOCALAPPDATA%`.

---

## Tras la 0.5.0: reportes #6, #8 y #9 de GitHub (sin commit)

Fecha: 2026-12-07. Reportes de leonkyo2-png. El juego no se ha ejecutado; los tres arreglos tienen prueba offline,
y su efecto en partida está por confirmar. El #7 (congelación al terminar un nivel) no tiene repro offline: lo prueba
el usuario jugando. Resultados: `logs/tests_issues_6_8_9.txt`; fila por fila en `BUG_MATRIX.md`, sección F.

### #6. 5.1: la consola dice surround

| | |
|---|---|
| Archivos | `src/kernel/kernel_xbox.c`, `src/kernel/kernel.h`, `src/apu/apu_core.c`, `src/apu/apu.h`; juego: `src/main.c` |
| Switch | ninguno: solo actúa si XAudio2 abre la salida a 5.1 |

- `XC_AUDIO` siempre contestaba estéreo. El DirectSound del juego lo lee una vez al arrancar y, con estéreo o mono, silencia el envío trasero de cada sonido 3D.
- Ahora `main.c` pregunta a la APU con cuántos canales abrió la salida (`mcpx_apu_output_channels`) y, si son 6, fija surround con `xbox_SetAudioSpeakerConfig` antes de que arranque DirectSound. El log lo dice: `[BOOT] console speaker setting: surround (5.1 output)`.
- Los bits AC3/DTS no se anuncian nunca: harían que DirectSound cargara en la APU el programa codificador, que el port no ejecuta.
- Tests: `kernel_audio_setting`, `kernel_eeprom_settings`, `apu_lifecycle` (más `apu_mixdown`, `apu_monitor`, `apu_irq` y `apu_dsp_ack`, sin cambios): PASS.

### #8. `RECOMP_FIX_STREAM_OFF`: una voz de stream parada no guarda segmentos

| | |
|---|---|
| Archivo | `src/apu/apu_vp.c` (`voice_off` y el PIO `VOICE_OFF`) |
| Switch | `RECOMP_FIX_STREAM_OFF` (por defecto activo; `=0` vuelve al comportamiento anterior) |

- DirectSound para una voz de stream quitando PERSIST y escribiendo `VOICE_OFF`; su flush (0x003B12DB) retira las dos SSL con E_ABORT y vuelve a la SSL A. El VP, como xemu, conservaba los dos contadores.
- `VOICE_ON` solo reinicia la posición. Si al repetir el combate el siguiente paquete llegaba tarde, la voz pasaba de la nueva SSL A a la B vieja, con audio de la partida anterior o con audio nuevo ya escrito en esos búferes, y luego entraba en la B nueva por el segmento de la vieja, saltándose su principio. Eso es el corte y vuelta de la música.
- Ahora `VOICE_OFF` de una voz de stream notifica la SSL actual como antes, vacía las dos (contadores, `ssl_seg`, `ssl_index` y el diagnóstico de `s_ss`) y lo hace con `voice_spin_lock`, para no cambiar los contadores mientras el hilo de frame lee esa voz.
- Test nuevo `tests/apu_stream`: para y rearranca una voz con el paquete siguiente tarde. `apu_stream` exige que la voz solo toque lo que se le da; `apu_stream_switch_off` (`--old` con `=0`) exige que vuelva a sonar la SSL vieja. `tests/apu_vp/test_main.c` gana el stub de `xbox_RecompFix` (antes no enlazaba, LNK2019).

### #9. `RECOMP_FIX_MENU_CAMERA` y `RECOMP_FIX_BOOT_MENU`: logo y menús a 4:3 de verdad

| | |
|---|---|
| Archivos | juego: `src/panoramica.c`, `src/desbloqueo.c`, `src/main.c` |
| Switches | `RECOMP_FIX_MENU_CAMERA` y `RECOMP_FIX_BOOT_MENU` (por defecto activos; con los dos a `0`, como en 0.5.0) |

- La 0.5.0 presenta a 4:3 los fotogramas del menú (`xbox_frontend_hint == 1`), pero `panoramica.c` seguía abriendo la cámara 3D que se dibuja ahí (el logo, la ciudad detrás de los menús): en el cuadro 4:3 salía la vista ancha apretada, con lo que en la Xbox queda fuera de pantalla.
- `MENU_CAMERA`: con la marca de menú, `sub_0002F7A0` y la proyección de la vista principal (`sub_00118540`) usan la cámara original, igual que el texto inicial. No suben `g_ws_cam_tick`.
- `BOOT_MENU`: en el primer arranque, `RunTitleMainLoop` (0x25730) llama a `LoadOptionalStartupBundle` (0x20BB80, `d:\startup.bndl`; `Startup.script` reproduce `LECLogo_domestic.swf`) antes de que `StartFrontEnd` (0xA32E0) llegue a `RunFrontEndFlow`, así que el logo se dibujaba con la marca aún a -1: panorámico. Ahora `main()` llama a `obiwan_frontend_boot()`, que pone la marca a 1 si no hay `RECOMP_LAUNCH_PAGE`. Un primer arranque solo muestra el logo y el menú. `RunFrontEndFlow` la baja a 0 al terminar, como antes.
- Los niveles se juegan en un proceso relanzado (`title_relaunch`, con `RECOMP_LAUNCH_PAGE`), donde la marca nunca es 1: el panorámico de la partida no cambia. Con `OBIWAN_NIVEL` el primer proceso solo hace el cambio de nivel y se relanza.
- Test nuevo `tests/panoramica_menu`: compila los `panoramica.c` y `desbloqueo.c` del juego sobre una memoria falsa (su propio `recomp_types.h`) y recorre arranque, logo, `RunFrontEndFlow`, nivel y proceso relanzado. Con el arreglo, logo y menú usan h = 60 (cámara original, sin tick) y los niveles h = 75,178 (16:9). `panoramica_menu_switch_off` (`--old`, los dos switches a 0) exige el fallo de 0.5.0: logo y menú con la cámara abierta.

### Build del juego

`cmake --build build\obiwan-claude-completo9-build`: rc=0, sin avisos en los archivos cambiados. `obiwan_recomp.exe`
157.244.928 bytes, SHA-256 `9dccb5107dbf25fd79f7b05e49475d82f0c7a0271250dc0d03f36ec9de81cdc4`. Mediciones: ninguna nueva;
nada se enciende por defecto salvo los tres arreglos.

## 0.5.1 (2026-12-08): rendimiento del combate, configurador y versión

### Rendimiento del combate

| | |
|---|---|
| Archivos | `work/obiwan-claude-completo/CMakeLists.txt`, `work/obiwan-claude-completo/tools/localiza_regs.py` (usa solo la biblioteca estándar: el Python del instalador la ejecuta con `OBIWAN_BUILD_PYTHON`), `templates/runtime/recomp_types.h`; `nv2a_pb_exec.c`, `nv2a_pb_scan.c` |
| Switches | `OBIWAN_LOCAL_REGS` y `OBIWAN_MSVC_OPT_HUGE` (CMake, `ON` por defecto desde 0.5.1; `OFF` compila como la 0.5.0); `RECOMP_FIX_PB_BULK_REGS` (activo; `=0` lo apaga) |

- `OBIWAN_LOCAL_REGS`: dentro de cada función traducida, los registros de la CPU invitada viven en variables locales y solo se vuelcan a memoria en llamadas y salidas, así que MSVC los puede tener en registros reales.
- `OBIWAN_MSVC_OPT_HUGE`: obliga a MSVC a optimizar también las funciones traducidas enormes que antes dejaba sin optimizar.
- `PB_BULK_REGS`: las tandas de escrituras de registros de la GPU en el pushbuffer se procesan en bloque.
- Medida: prueba de combate grabada (mismas pulsaciones): 0.5.0 ~151-158 fps de media y 23-26 s por debajo de 120 (3-6 por debajo de 60); con los tres, ~306-320 fps y unos 2 s por debajo de 120. Datos locales en `perf/` (no se publican: llevan capturas del juego).
- Coste: la compilación pasa de 253 s a 604 s con 4 hilos; `instalar_obiwan.py` sube la estimación de su barra (900 s con ≤ 4 hilos).

### Configurador

- `[Game] desbloquear_niveles` (página Jugar, sección Partida; apagado por defecto) pone `RECOMP_DESBLOQUEAR_TODO=1`. La ayuda avisa de que el juego lo guarda en el perfil y no se deshace.
- `[Graphics] sombras_suaves` (página Sombras; `no` pone `RECOMP_FIX_SHADOW_SOFT=0`, el filtro 2×2 exacto de la NV2A). El interruptor `SHADOW_SOFT` de la lista de arreglos usa ahora esa clave.
- Perfil rápido `1440p` (escala 3, MSAA 4×, anisotrópico 16×, mipmaps, 16:9).
- Lista de arreglos: `BOOT_MENU`, `MENU_CAMERA`, `PB_BULK_REGS` y `STREAM_OFF`, con su texto en cinco idiomas (`comprobar_textos.py`: 290 filas TX OK). Configurador y lanzador compilan sin avisos (`/W4 /WX` en el configurador).
- Botón de Instagram en la página Créditos y en el instalador (`setup_obiwan.c`), junto a ModDB, YouTube, Ko-fi y Patreon.

### Build de la 0.5.1

Compilada como en el instalador (`OBIWAN_BUILD_PYTHON` definido: troceo, registros en locales y optimización de funciones grandes), `rc=0`: `obiwan_recomp.exe` 153.308.672 bytes, SHA-256 `f523f4b9f2878e8456e741ee73b6ececc6757138f597de4f84a15fd60abe56ac`. Pruebas en `TEST_RESULTS.txt`, sección 12.

---

## Cambios en el harness y en los tests (no afectan al juego)

| Archivo | Qué |
|---|---|
| `tests/perf_offline/` (nuevo) | `perf.exe`: compila el renderer real (`nv2a_gpu_tt.c` y lo que incluye) con stubs del kernel, sin el juego. Reproduce un frame sintético de 1.900 draws y mide walk, draws, envíos y llamadas D3D11. Opciones: `--digest` (hashes de salida), `--cases` (67 casos: primitivas, índices de 16/32 bits, vértices inline e intercalados, cambios de constantes, texturas, shaders y RT, estados repetidos, vuelta del pushbuffer, memoria fuera de rango), `--lose-device`, `--fail-sweep create/map/alloc`, `--fail-create N`, `--scenario`, `--classes` |
| `tests/perf_offline/perf.c` | Los stubs de la ventana (`xbox_FramebufferWindowPresent`, `xbox_FramebufferSetGpuOwned`) cuentan los fotogramas entregados y respetan la propiedad del renderer, como `fb_present.c`. `g_lost_presents` cuenta los `Present` sobre el dispositivo perdido |
| `tests/perf_offline/cases.inc` | `lose_device_test` comprueba las entregas a la ventana y que no haya draws ni `Present` tras la pérdida. Con `GPU_LOST_WINDOW=0` lo informa como INFO |
| `tests/perf_offline/run_all.cmd` | Digest a 0 y a 1 de `WALK_SW3D_SKIP`, `WALK_VTX_ARRAYS` y `GPU_SURFACE_MAPPED`; casos; pérdida de dispositivo; barridos; `:mapped_off` y `:lost_window_off`; tiempos en WARP y en hardware a 4:3 y 16:9 |
| `tests/jinha5h/pruebas.c`, `run_all.cmd` | Pruebas añadidas antes de esta auditoría que había que conservar (ver encargo) |
| `tests/diag_offline/` (nuevo) | `test_diag.exe`: veredictos, formato de `[DIAG]`, tapado de rutas e informe de una sesión sintética (100 pruebas). Con un log real como segundo argumento escribe su informe en `<carpeta>\real.txt` |
| `offline_audit/tools/` | `inventario_assets.py` (inventario de las ISO), `test_float_scan.py`, `mutate.py` (mutaciones del digest), `ab.py` (A/B de velocidad entre dos exe), `ab_env.py` (A/B del mismo `perf.exe` con `RECOMP_FIX_<X>=0` frente a `=1`, ejecuciones alternadas) |
| `offline_audit/dx12_probe/` | Sonda Direct3D 12 offline: compila el HLSL del renderer sin tocarlo, crea sus 18 pipelines y dibuja en WARP y en la GPU. Ver `DX12_FEASIBILITY.md` |

## Medida final del walk (misma sesión, A/B alternado)

`tools/ab_env.py` con `WALK_SW3D_SKIP,WALK_VTX_ARRAYS`, hardware, 200 fotogramas (20 de calentamiento), 9 ejecuciones por lado:

- Cambios apagados: walk mediano 2,334 ms. Encendidos: 2,015 ms. **−0,319 ms (−13,7 %)**.
- Contadores idénticos en los dos lados: 2.297 llamadas D3D11, 313 draws, 312 envíos, 1.588 fusionados.
- Log: `logs/ab_final_env.txt`.

El −18 % de `PERF_PROFILE.md` se midió antes, en otra sesión. El −13,7 % es la cifra a citar, porque A y B se midieron alternados en las mismas condiciones. El `run_all` final dio tiempos absolutos unas 2 veces más bajos que los anteriores en todo (también `present` y GPU), así que el cambio es del entorno y esos tiempos no se comparan con los de antes.

## Análisis estático

`cl /analyze` de `src/kernel/nv2a_gpu_tt.c` (que incluye el ejecutor TT, `nv2a_d3d11*.inc` y `nv2a_sw3d.inc`) con los defines y rutas del build del juego, en el árbol de trabajo y en una copia de HEAD (`git archive`):

- 97 avisos en bruto en cada uno, 0 errores.
- Comparados sin números de línea: 80 avisos únicos en cada lado. Los 9 que difieren son los mismos C6246 (variable que tapa otra) cuyo texto incluye un número de línea.
- **El árbol de trabajo no añade avisos respecto a HEAD, y no hay ninguno en las líneas cambiadas.**
- Hay 15 avisos más, todos en el harness nuevo (`perf.c`, `cases.inc`): C6308 `realloc` (seguido de `CHECK`, que aborta), C6385/C6001 en tablas locales del muestreador y de los casos, y C6031 por no mirar lo que devuelve `_putenv`. Son solo de prueba y no se compilan en el juego.

## Dependencias del ejecutable (inspección, sin ejecutarlo)

`dumpbin /dependents /headers /imports` → `logs/deps_final.txt`:

- Solo DLL de sistema: `d3d11`, `D3DCOMPILER_47`, `XINPUT1_4`, Media Foundation, CRT de release (`VCRUNTIME140`, `api-ms-win-crt-*`).
- Sin runtime de depuración y sin `d3d12.dll`.
- ASLR (`Dynamic base`, `High Entropy VA`) y `NX compatible`.

## Idiomas: Francia, Alemania e Italia

Repo `obiwan-integracion`, carpeta `tools/` (3 archivos, +33 −12). El juego
no cambia. Detalle y pruebas en `EDICIONES.md`.

| Archivo | Cambio |
|---|---|
| `tools/obiwan_ajustes.h` | `[Language] edicion` admite france, germany e italy. Nuevas entradas en `aj_ediciones` con el SHA-256, el tamaño y el title ID de cada XBE, la build `obiwan-claude-completo-9`, código USA e idioma Xbox fr 4, de 3, it 6 |
| `tools/lanzador_obiwan_completo9.c` | Los dos mensajes que decían «España» nombran la edición elegida |
| `tools/configurador_obiwan_textos.h` | `T_NOTA_EDICIONES` (5 idiomas) menciona castellano, francés, alemán e italiano |

Ejecutables recompilados (los anteriores, en `backup_exes_antes_idiomas/`):

- `Obi-Wan.exe` bd90b72ad81f394f59e43f7108327c42122594de54b290d1b0026e29c46e2ea1
- `Jugar Obi-Wan.exe` 94ef8f9d5788b4c7c87588bfc970cc5db463b374856ad1b3fc591810b33a2c34
- `Configurar Obi-Wan.exe` f3436c84ea1ae841540bbe95e8973ec06606d6bfc3643fbbf4a405c4af4adf85

Herramientas nuevas en `offline_audit/`:

- `tools/ediciones_iso.py`: inventario de las ISO, solo lectura.
- `tools/comparar_ediciones.py`, `tools/formatos_ediciones.py` y `tools/swf_acciones.py`: comparación con la USA.
- `ediciones_test/`: prueba de la tabla, el ini y el lanzador con los 6 XBE reales. 181 bien, 0 mal.

## ISO reducidas

No cambia nada del repo fuera de `work/offline_audit/`. Detalle en
`EDICIONES.md`, «Reducir las ISO».

Durante las pruebas las ISO originales solo se leyeron. El 2026-12-07, con
el OK del usuario, se sustituyeron por las reducidas en la carpeta de ISO
del usuario (mismo nombre) y se borraron
las originales. El SHA-256 se comprobó antes y después de moverlas.

- `tools/reducir_iso.py`: rehace cada ISO como xiso compacta (solo la
  partición del juego, sin vídeo ni relleno). Antes de renombrarla la vuelve
  a leer y la compara con el inventario de la original.
- `iso_reducidas/`: el `<edición>.json` de cada ISO reducida (tamaño,
  SHA-256, archivos) y un `.gitignore` que deja fuera `*.iso`. Las 6 ISO
  ocupan 12,52 GB en total; las originales ocupaban 43,73 GB.
- `iso_test/test_importar_iso.c` + `build_test_importar_iso.cmd`: el
  importador real del configurador (`configurador_obiwan_tareas.inc`, sin
  cambios) con las ISO reducidas. 59 bien, 0 mal.
- `iso_test/comparar_extraccion.py`: compara el `EXTRACCION.json` importado
  con el inventario de la ISO original.
- `iso_test/comprobar_instalador_iso.py`: el lector de ISO del instalador
  (`tools/instalar_obiwan.py`, sin ejecutar su `main()`) con las ISO
  reducidas. 9 bien, 0 mal.
