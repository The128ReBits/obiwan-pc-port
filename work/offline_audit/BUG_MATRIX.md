# Matriz de fallos — auditoría offline (2026-12-06)

Árbol: `work/xboxrecomp-claude-completo9`, sin commit. El juego no se ha ejecutado: todo lo de aquí sale de
código, harness offline (`tests/perf_offline/perf.exe`, `tests/jinha5h`, `tests/blockres`), análisis de assets
(`tools/inventario_assets.py`) y los documentos del proyecto (`docs/ESTADO_FALLOS_0.3.0.md`,
`docs/CLAUDE_rendimiento_y_fallos_2026-11-25.md`, `tests/blockres/resultado.txt`, `codex-tarea-3-registro.md`).

**Resultado:**
- **demostrado**: hay repro offline que falla sin el arreglo y pasa con él, en WARP y en hardware (RTX 5070 Ti).
- **documentado**: entendido y medido, sin arreglo (por diseño o por prioridad).
- **requiere partida**: no se puede reproducir ni descartar sin jugar.

Los logs citados están en `offline_audit/logs/`.

## A. Encontrados y arreglados en esta auditoría

| Síntoma | Causa / hipótesis | Archivo / función | Repro offline | Fix | Test | Resultado | Riesgo restante |
|---|---|---|---|---|---|---|---|
| Cierre (0xC0000005) en `gsurf_upload` si la superficie de color o zeta apunta fuera de la RAM y de la ventana contigua | `gpu_surface_copy_room` solo comprobaba bases dentro de la ventana de 64 MB. Una base en el hueco entre el último espejo de RAM y la ventana, o por encima de la ventana, no se comprobaba: `UpdateSubresource` leía memoria del host sin mapear y un readback escribía en ella | `gpu_tt/kernel/nv2a_d3d11.inc`, `gpu_surface_copy_room` (l. 343-369) | `perf.exe warp --cases o_surface_gap` y `o_surface_above`. Con `RECOMP_FIX_GPU_SURFACE_MAPPED=0` sale con 0xC0000005 | `RECOMP_FIX_GPU_SURFACE_MAPPED` (activo; `=0` restaura): fuera de la ventana se aplica la misma regla que texturas, vértices y blits (`tt_guest_span_valid`): RAM desde 0x1000 hasta su tamaño mapeado | `run_all.cmd` `:mapped_off` exige el fallo con `=0`; casos `o_surface_*` PASS; digest idéntico a 0 y a 1 (WARP/HW, 4:3/16:9) | **demostrado** (`cases_warp.txt`, `cases_hw.txt`, `perf_run_all_*`) | Las superficies del título son offsets físicos dentro de la RAM: solo afecta a offsets erróneos. No se ha demostrado que sea la causa de los cierres históricos de `SA_05`/`L05_7` (`0x84010000`, cubiertos por `GPU_SURFACE_BOUNDS`) |
| Cierre o imagen negra al arrancar si falla un `Create*` del renderer (memoria de vídeo, reset del driver) | `gpu_init` creaba shaders y constant buffers sin comprobar el resultado. Con uno a NULL, el primer clear pasaba el buffer nulo a `UpdateSubresource` (access violation en d3d11.dll); otros fallos dejaban el renderer activo dibujando mal | `nv2a_d3d11.inc`, `gpu_init` (l. 2039-2056) | `perf.exe <dev> --scenario --fail-create N`, N = 1..24, con el switch a 0 y a 1 (`init_check_ab.txt`). Con `=0`: N = 20, 21 y 22 se caen (rc 139); N = 6, 7 y 23 dan imagen errónea (negro en vez de amarillo) | `RECOMP_FIX_GPU_INIT_CHECK` (activo): si falta cualquiera de los 12 objetos básicos, `gpu_init` devuelve 0 y entra el renderer software | Barrido `--fail-sweep create`: 64 puntos × 2 = 128 ejecuciones por dispositivo, 93 recuperadas, 35 a software, **0 caídas, 0 cuelgues, 0 degradadas** (`sweep_*_create.txt`) | **demostrado** en WARP y HW | Más conservador: con `=1`, 5 puntos que antes se recuperaban (N = 1, 3, 4, 5, 10) pasan a software. Es más lento, pero no se cae ni dibuja mal |
| Tras perder la GPU en mitad de la partida (DEVICE_REMOVED/RESET), la ventana deja de recibir los fotogramas del renderer software; el log repite «graphics device lost» en cada frame | `nv2a_gpu_tt_active()` decide una sola vez, así que tras la pérdida cada flip seguía llegando a `nv2a_gpu_tt_present`. `gpu_present` seguía dibujando y presentando sobre el dispositivo muerto. El traspaso de v0.16 en FLIP_STALL solo actúa si este renderer está apagado, y `fb_present.c`, ya sin modo GPU, volvía a leer la dirección de `AvSetDisplayMode` con su propio reloj | `src/kernel/nv2a_gpu_tt.c`, `nv2a_gpu_tt_present` (l. 499-521) | `perf.exe <dev> --lose-device` con `RECOMP_FIX_GPU_LOST_WINDOW=0`: 4 draws y 4 `Present` sobre el dispositivo perdido y 0 fotogramas a la ventana (`lose_window_off_*.txt`) | `RECOMP_FIX_GPU_LOST_WINDOW` (activo): con `s_gpu_mode == 0` el fotograma software terminado va a la ventana (`WindowSet` + `WindowPresent`), igual que el flip propio del ejecutor TT sin dispositivo | `--lose-device`: 0 draws, 0 `Present` tras la pérdida, 2 entregas por frame con base 0x80100000 y pitch 2560, píxeles correctos (`lose_window_on_*.txt`). `run_all.cmd` `:lost_window_off` exige el fallo con `=0`. jinha5h: 83 PASS | **demostrado** en WARP y HW | No se ha probado con una pérdida real del driver (TDR) en partida. La ventana usa el pitch de la superficie, sin AA: el renderer software del ejecutor TT no tiene AA |

## B. Encontrados en la auditoría, documentados y sin arreglar

| Síntoma | Causa / hipótesis | Archivo / función | Repro offline | Fix | Test | Resultado | Riesgo restante |
|---|---|---|---|---|---|---|---|
| Los lotes de puntos y líneas no se dibujan | Ni D3D11 ni el raster software implementan `POINTS`, `LINES`, `LINE_LOOP` ni `LINE_STRIP` | `gpu_tt/kernel/nv2a_pb_exec.c` l. 2036 y 3393-3404; `nv2a_pb_exec.c` l. 3265 | `--cases`: `l_lines`, `l_strip`, `l_loop`, `l_loop32`, `p_points`, `p_arrays` fallan en WARP y en HW | Solo diagnóstico: un aviso por tipo en el log (`[NV2A] … points and lines are not implemented`) | `run_all.cmd` acepta solo esos 6 FAIL | **documentado** | Si el título usa puntos o líneas (partículas, depuración), faltarán. El log de partida lo diría |
| Una textura swizzled reescrita por la CPU puede tardar hasta 4 ticks en verse | Por diseño, para ir más rápido: el contenido se comprueba uno de cada cuatro ticks (`texc_epoch`) | `gpu_tt/kernel/nv2a_sw3d.inc` | caso `s_tex_rewrite`: se ve 1 frame tarde en HW y 2 en WARP | `RECOMP_TEX_CHECK_KICK=1` comprueba en cada kick | el caso admite 6 frames | **documentado** | Parpadeo de un frame en texturas animadas por CPU |
| La reproducción de capturas puede caerse si falla `malloc` del z-buffer | `cap_state(load)` no comprueba `malloc` antes de hacer `fread` sobre el resultado | `gpu_tt/kernel/nv2a_pb_exec.c`, `cap_state` (l. 4030-4034) | no reproducido: solo con memoria agotada | — | — | **documentado** (solo herramienta de captura; el jugador no pasa por aquí) | Bajo |
| La línea «graphics device lost» no tenía límite y se repetía en cada frame tras la pérdida | Consecuencia del fallo de `GPU_LOST_WINDOW` (fila A3) | `nv2a_d3d11.inc` ~l. 5839-5855 | `lose_window_off_*.txt` | Queda resuelto por `GPU_LOST_WINDOW`: tras la pérdida ya no se llama a `gpu_present` | `lose_window_on_*.txt`: una sola línea | **demostrado** (indirecto) | Con `=0` vuelve a repetirse |

## C. Robustez del renderer ante fallos (barridos offline)

En WARP y en HW, cada `Create*`, `Map` y reserva propia del renderer falla por turno en un escenario con
cambios de constantes, texturas, shaders y RT (`--fail-sweep`):

| Barrido | Puntos | Ejecuciones | Recuperadas | A software | Degradadas | Caídas | Cuelgues |
|---|---|---|---|---|---|---|---|
| create | 64 | 128 | 93 | 35 | 0 | 0 | 0 |
| map | 88 | 176 | 176 | 0 | 0 | 0 | 0 |
| alloc | 27 | 54 | 54 | 0 | 0 | 0 | 0 |

- Pérdida del dispositivo en `Present`: pasa a software y sigue (fila A3).
- Índices de 16/32 bits, todas las primitivas de triángulos, vértices inline e intercalados, estados repetidos,
  vuelta del pushbuffer y memoria fuera de rango: 61 casos PASS en cada dispositivo (`cases_*.txt`).

## D. Fallos abiertos del juego (docs del proyecto): qué aporta la auditoría offline

| Síntoma | Causa / hipótesis | Archivo / función | Repro offline | Fix | Test | Resultado | Riesgo restante |
|---|---|---|---|---|---|---|---|
| **Jin'ha `L02_1a` (bloqueante)**: escena 3D azul o negra con el HUD visible, a rachas | Capa dibujada tarde o selección errónea de superficie en el intercambio. El código actual usa la dirección de pantalla del XDK si la vista recibió RGB | `nv2a_gpu_tt.c` `nv2a_gpu_tt_present` (`prefer_color_draw`), `nv2a_d3d11.inc` (vistas, `gsurf_*`) | Sintético: jinha5h a/b/c/d (scanout, superficies aliadas, orden clear/draw/blit/resolve/present a 1× y 4×, presión de 48 superficies) y sonda de etapas: 83 PASS | Ninguno nuevo en esta auditoría | jinha5h 83 PASS (`tests_jinha5h_*.txt`) | **requiere partida**: tramo del tester con `RECOMP_RENDER_TRACE` | La traza real puede seguir un camino que el sintético no cubre |
| Escape `L02_4`: parpadeo ocasional | Selección de color o conservación del target con MSAA | `nv2a_d3d11.inc` | jinha5h `c:` con 4× PASS | — | — | **requiere partida** (misma cámara, `GROW_SURFACE_COLOR=0`) | — |
| Jin'ha: losa translúcida vertical sobre el agua | Parece el reflejo de un tronco (`CUBE_REFLECT`) | `nv2a_d3d11.inc` (cubemaps) | sin repro: hacen falta los datos del nivel en un frame real | — | — | **requiere partida** (`RECOMP_FIX_CUBE_REFLECT=0`) | — |
| Jin'ha: bloques pálidos sin textura, de 115 a 55-75 fps | Solo con `FF_GPU=1` y simulación a 1000 | ruta FF GPU (experimental, apagada por defecto) | — | — | — | **requiere partida**; `FF_GPU` sigue apagado por defecto | Ninguno con los valores del jugador |
| Sombras solo en Obi-Wan | `sombras_personajes` vale 1 sin perfil; el juego exige `CastShadows` y un modelo | lógica del juego y ajustes | — | — | — | **requiere partida** | — |
| Cascada verde o pixelada; Theed blanco/azul; borde del agua en Naboo; destello de cinemática | sin hipótesis firme | — | — | — | — | **requiere partida** | — |
| Vídeos: «ampliar» recorta un 25 % | Cambio hecho antes: `RECOMP_FIX_MOVIE_SAFE_FIT` | `panoramica.c` | — | — | — | **requiere partida** | — |
| Menú a 67-98 fps según la carga | CPU y sincronización: espera `00370913` (`BlockOnResource`) | XDK traducido + ejecutor TT | Walk −13,7 % en el frame sintético (cambios 1 y 2 de `CHANGES.md`; A/B alternado en la misma sesión, `logs/ab_final_env.txt`; el −18 % de `PERF_PROFILE.md` es de una medida anterior). BlockRes LASTUSE/SNAPSHOT: 29 PASS en `tests/blockres` | cambios 1 y 2 (walk); BlockRes ya entregado por Codex, sin activar | jinha5h + blockres 83 PASS | **mejorado y medido offline**; fps reales: **requiere partida** | La concurrencia real CPU/NV2A no la reproducen las pruebas |
| **0.5.0: en partida los FPS no suben tras las optimizaciones** (RTX 5070 Ti, 1440p 165 Hz, escala 4,5 = 3840×2160 interno, MSAA 8×) | Sin datos: las optimizaciones (cambios 1-2 y 7-10) se midieron en el frame sintético, y los logs de partida (modo normal) no dicen qué limita. Con esa escala y MSAA puede limitar la GPU, el tope/vsync o la CPU del juego; las optimizaciones solo actúan sobre el hilo de render | `nv2a_gpu_tt.c` (módulo diag), `diag_veredicto.h`, `tools/obiwan_informe.h` | `tests/diag_offline` (100 PASS): sesión sintética de 120 s y su informe; logs reales de esta noche leídos en local | `RECOMP_DIAG` (con «Jugar y medir»): una línea `[DIAG]` por segundo con veredicto y un `informe-<fecha>.txt` al cerrar | `test_diag.exe` 100 PASS; digest con `RECOMP_DIAG=1` igual salvo `calls` | **requiere partida** («Jugar y medir» una vez) | Ninguno con `RECOMP_DIAG` apagado (por defecto). Encendido: un hilo que despierta 1 vez/s, consultas de timestamp por frame |
| Combate: parones de 5,7 s con el candado DISPATCH retenido | Retención de 5708 ms por el hilo 7184, sin punto seguro; no es render | kernel (gate DISPATCH) | sin repro offline | `RECOMP_FIX_GATE_HOLD_TRACE=1` (opcional) nombra la función | — | **requiere partida** | — |
| Caídas de fps al entrar en zonas o al aparecer enemigos | Por confirmar: el render ya tiene índices de texturas y superficies | — | — | — | — | **requiere partida** (p99 por hilo) | — |
| 360 marcadores de traducción (316 en XGRPH) | Datos o código no alcanzado | `recomp/gen` | — | — | — | **requiere partida** (trazas de alcanzabilidad) | — |

## E. Assets (inventario de las ISO y de `private/game/usa`)

Detalle en `INVENTARIO_ASSETS.json/.csv`. Los originales no se han tocado.

| Síntoma | Causa / hipótesis | Archivo | Repro offline | Fix | Test | Resultado | Riesgo restante |
|---|---|---|---|---|---|---|---|
| `crawl.bndl` truncado en los discos USA y Europe: al último miembro (`m_battle_15_lp.wav`) le faltan 1.534.338 de 2.904.072 bytes | Así viene en el disco original. En el disco español está completo (cabecera `BUNDLE 483`) | `data/.../crawl.bndl` | `inventario_assets.py` (error `truncado`) | Ninguno: el `NtReadFile` del port devuelve la lectura corta igual que la Xbox (`kernel_file.c` l. 478-520) | — | **documentado** | Si el juego reproduce ese miembro desde el bundle, el bucle sonará cortado, igual que en la consola. El `.WAV` suelto está completo |
| 37 referencias rotas (p. ej. `rodian-dagger.dsc`, `09_ffield_09.sur`) | Restos del desarrollo en archivos `.act_sup`; no están en ningún archivo, snapshot, XBE ni bundle | 6 `.act_sup` de los capítulos 1, 3 y 5 | inventario | — | — | **documentado** (datos originales) | Ninguno si el juego las ignora, como en la consola |
| 10 snapshots con nombres de textura repetidos | Datos originales; el juego usa una de ellas | `snapshot/__L03_7a_ss.tx` y otros | inventario | — | — | **documentado** | — |
| `__cache.res`: 84 entradas sin archivo | Datos originales | `__cache.res` | inventario | — | — | **documentado** | — |
| `b500c41.wav`: el bundle tiene ADPCM y el suelto, PCM (mismo audio) | Datos originales | `crawl.bndl` | inventario | — | — | **documentado** | — |
| Falsos positivos de NaN/Inf en el escáner | Bitmaps de fuentes, máscaras de bits y vectores `NORMPACKED3` (0x7FC00000 = (0,0,511)) | `tools/inventario_assets.py`, `float_scan` | `tools/test_float_scan.py` (6 casos) | Solo cuentan si ≥ 3 de las 4 palabras vecinas son floats reales distintos de cero; se excluyen los patrones `NORMPACKED3` | `test_float_scan.py`: TODO OK | **demostrado**: 0 NaN/Inf reales | El escáner ya no detecta un NaN positivo canónico real (indistinguible de `NORMPACKED3`) |
| Formatos NV2A | — | snapshots `.tx` | inventario | — | — | **0 formatos sin soporte**; integridad 100 % frente a `EXTRACCION.json`; 0 huérfanos | — |
