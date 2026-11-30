# Estado de los fallos — versión 0.3.0 (rama `integracion/fusion-20261130`)

Estados: **verificado en juego** · **verificado por prueba aislada** · **compilado** (sin prueba propia) ·
**abierto** · **descartado**.

Todo lo de aquí está en el código integrado y compila en la rama. Una prueba en juego vale **para el exe en el que se
hizo**: ninguna se ha repetido todavía con el motor candidato de 0.3.0 (hash al final). Las rutas de evidencia son
relativas a `%LOCALAPPDATA%\ObiWanRecomp-dev` (privado, no se publica).

## Motores citados

| Nombre | SHA-256 de `obiwan_recomp.exe` | Qué es |
|---|---|---|
| F1 | `274e4fab…a7f0` | `Fusion-20261130`: barrido de niveles, capturas, ventana, filtro de sombras |
| F2 | `8a32b8d3…ef6f` | `Fusion-Rendimiento-20261130`: el motor **medido en juego** |
| F3 | `3b165bc7…0483` | `Fusion-Rendimiento-20261130`: empaquetado después, con la caché de superficies |
| F4 | `284ac127…f3e9` | `Fusion-Investigacion-20261130`: última de Codex, IPO+PGO, **verificada con el juego cerrado** |
| **R** | `a179f69d…780c` | candidato 0.3.0: compilado desde limpio el 30-11 en la rama, sin IPO/PGO; **sin pruebas en juego todavía** |
| C9 | (completo-9, 25-11) | pruebas de Claude: `docs/CLAUDE_rendimiento_y_fallos_2026-11-25.md` y su historial |

## Arreglados

| Nivel / entrada | Síntoma | Cambio | Commit | Motor | Evidencia | Estado |
|---|---|---|---|---|---|---|
| Escape `L02_4` | triángulos rojos | varios paquetes `INLINE_ARRAY` dentro de un `BEGIN/END` (`gpu_tt/kernel/nv2a_pb_exec.c`) | `d0f1206` | F1 | 180 capturas seguidas, cobertura roja mínima 99,965 % en la zona central (`Fusion-20261130\Verificacion-Fusion.json`, `escape_gate_center_color_check`); 66 en `final-visual-escape`; Daniel vio la mejora | verificado en juego |
| Jin'ha `L02_1a` y 11 de 27 niveles | pantano plano gris verdoso, rocas blancas; corrupción | `RECOMP_FIX_PB_GET_LIVE` | `a22a812` | C9 | barrido de 27 niveles con `PB_BOUNDS` 0; A/B sin coste de fps (historial de Claude) | verificado en juego |
| `d24` (mucho audio) | ~32 fps | `RECOMP_APU_IDLE_SCAN` (voces apagadas fuera de la exploración) | `5109761` | C9 | 31,6 → ~88 fps (historial de Claude) | verificado en juego; repetir con el candidato y escuchar voz y música |
| WAV de todos los niveles | lecturas de PCM desalineado rechazadas por Windows | `RECOMP_FIX_WAVE_BUFFERED_READ` (`kernel_file.c`) | `d0f1206` | F1 | 26 niveles: 0 fallos de lectura WAV, 0 llamadas indirectas ausentes (`tests_direct_launch`). Los avisos de **creación** de WAV en caché de logs antiguos son otra cosa | verificado en juego |
| `SA_05`, `L05_7` | cierre leyendo `0x84010000` | `RECOMP_FIX_GPU_SURFACE_BOUNDS` (preventivo) | `a22a812` | C9 | 90 s por nivel, 0 FATAL; el aviso nunca saltó, así que la causa exacta no está demostrada | verificado en juego (sin causa) |
| Código traducido | `WBINVD` en `0x0036FF13` sin traducir (56 ejecuciones) | `_mm_mfence` en el generador; ahora antes de escribir `recomp_observed_entries.c` | `d0f1206`, `3a1760c` | candidato | regeneración limpia desde el XBE USA el 30-11: `recomp_0258.c:8118` → `_mm_mfence(); /* wbinvd */` | verificado por prueba aislada |
| Escenas 3D | más envíos de los necesarios | agrupar dibujos con distinto origen de vértices (`RECOMP_FIX_MERGE_VERTEX_OFFSETS`) | `d0f1206` | F4 | `merge-offset-probe.log`: 3 → 2 envíos, misma geometría y barrera; `pb_check.cmd` 9 casos | verificado por prueba aislada |
| `CopyRects` | con 48 superficies ocupadas podía expulsar su propio origen | caché de superficies con origen protegido | `d0f1206` | F3/F4 | `blit-lru-probe.log`; 500 000 consultas coinciden con el recorrido; 4 M búsquedas 219,6 → 19,0 ms (sintético) | verificado por prueba aislada |
| Sombras | filtro suave de 9 muestras | `RECOMP_FIX_SHADOW_PCF4` (4 *gathers*, «rápido», por defecto) | `a22a812` | F1 | 1 048 576 muestras en wrap/clamp/border/mirror, error máx. 4,08·10⁻⁶ (`pcf_shadow_gpu`) | verificado por prueba aislada |
| Sombras L03 | sombra de Obi-Wan despegada de los pies | `ZBIAS_UNITS`, `ZBIAS_SLOPE`, `ZBIAS_FLOAT` | `a22a812` | C9 | Daniel: mejora parcial («no tan fuertes») | compilado; mejora parcial en juego |
| Agua L01, L03 | reflejo leído como textura plana | `RECOMP_FIX_CUBE_REFLECT` (cubemaps) | `a22a812` | F1 | `L03_6a`: 3 dibujos con `cube_active 1` (`visual.naboo`), prueba de que se usa la ruta | compilado; falta ver el resultado |
| Varios | texturas de volumen, luz de dos caras, niebla generada | `VOLUME_TEX`, `FF_LIGHT2`, `FF_FOGGEN` | `a22a812` | — | — | compilado |
| Ajustes → juego | dos ventanas | `Obi-Wan.exe` con ventana anfitriona | `d0f1206`, `3a1760c` | F1 | `integrated-royale\windows.json`: 395 muestras, un solo HWND, 3 procesos invitados | verificado en juego (F1); repetir foco, mando, sin bordes, cambio de nivel y vuelta a ajustes |
| Imagen | 16:9, HUD 4:3, menús, vídeos, FOV, distancia | `panoramica.c` y ajustes | `a22a812`, `d0f1206` | F1 | 26 arranques con 4K interno (`internal_4k`) | 4K verificado en juego; falta revisar FOV y distancia en intro, cinemáticas y sombras |
| Entrada | informe USB con reloj grueso (15 ms) | espera de alta resolución | `d0f1206` | F2 | 165/165 informes, mediana 1 ms, p95 4 ms (antes 150/165, 2 ms, 4 ms); no mide mando → pantalla | verificado por prueba aislada |

## Abiertos

| Nivel | Síntoma | Qué se sabe | Qué falta |
|---|---|---|---|
| Escape `L02_4` | parpadeo ocasional | no aparece en las 180 capturas | mismo encuadre y frames con log de órdenes; referencias en `barrier-flicker-fxaa/msaa/off` |
| Jin'ha `L02_1a` | cascada verde o pixelada (Obi Comp #7) | material en `release-visual-jinha`, `waterfall-capture-a` | mismo ángulo; ver si falla la textura, el shader o la composición |
| Theed `L01_1` | escena blanca o azul hacia los 20 s (pruebas de panorámica) | capturas en `release-visual-theed` a 4K | repetir el recorrido original |
| Naboo `L03_6a` | borde duro del agua frente a la escalera | la ruta del cubemap se ejecuta | F12 en ese punto |
| Naboo | salto sobre el agua | se trata como lógica del juego | reproducción que lo ligue a otro subsistema |
| ¿? | destello de la cinemática inicial antes de un nivel | no reproducido | saber en qué nivel o un vídeo |
| L03 | fallos menores de sombras | mejora parcial | escena fija con `RECOMP_FIX_ZBIAS_FLOAT=0` y `=1` (misma cámara) |
| Vídeos | «ampliar» recorta un 25 % del cuadro 4:3 | las películas traen franjas dentro del 4:3 | ver qué cintas llenan el 4:3 y si se cortan subtítulos |
| Menú | 67–98 fps según carga | ver «Menú» | diseño de copia al publicar |
| Combate | ~7–8 ms/frame de CPU del juego | perfil C9 | acelerar el código recompilado |
| Traducción | 360 marcadores en 328 direcciones (316 en XGRPH) | pueden ser datos o código no alcanzado | trazas y alcanzabilidad antes de contarlos como fallo |

## Menú: espera `00370913`

- Carga variable [F2, a 4K]: 1100–1190 dibujos → 92,87 fps y 5,30 ms de órdenes por frame; 1350–1600 → 66,77 fps y
  7,15 ms; presentar ≈ 0,05 ms; GPU 3D 8,2 %. Con 1210–1230 dibujos, 4K 95,2 y 720p 94,7 fps: no depende de la
  resolución. Es CPU y sincronización.
- `00370913`: mediana de 95 043 llamadas y 501 ms contabilizados por segundo en 46 ventanas
  (`legacy_menu_fence_00370913`); incluye comprobaciones ya satisfechas y se solapa con el hilo gráfico.
- La espera ocurre en `003708B0`, que mira si el recurso está activo. Si lo está, espera en `00370913` la marca más
  reciente del dispositivo; si no, en `00370925` la marca del propio recurso. Bloquear vértices (`0036B1D0`) entra en
  esa ruta según los flags.
- Idea segura: copiar vértices e índices **al publicar** y registrar dependencias por recurso. Hay que respetar
  semáforos, lecturas, invalidación de caché, la vuelta del búfer y el orden de la cola. Adelantar `GET` o dar por
  hecha una marca sin esa garantía corrompe la imagen.
- Descartado: procesar la cola en el mismo hilo (76,17 → 45,32 fps), reparto adaptativo de vértices (regresión).
  `FF_GPU` en el menú: 75,15 frente a 76,87 fps. `RECOMP_FIX_CS_SHADOW_CACHE=1` queda optativo: cuesta fps en Naboo.
- Funciones calientes (`pgo-coverage-summary.txt`): `sub_003ADB8F`, `sub_0002FFA0`, `sub_0010BD40`. Hay que medir
  antes de tocarlas.

## Fps altos

Mina `L02_3` [F4, archivado]: pico de 573,14 fps en una muestra de 1,002 s, mediana 324,47, 73 dibujos por frame.
Naboo con carga comparable: 71–76 fps. 500 fps sostenidos exigen 2 ms por frame en total. Hay que comparar la misma
cámara, escena, ajustes y exe, y dar tiempos de frame con percentiles, no solo el pico.

## Descartado

- `RECOMP_APU_IRQ_HOLDOFF`: sin efecto; no está en el código integrado.
- `SA_09` (d27): muere el bot de pruebas; no prueba un fallo del motor.
- `L05_4a` a «31 fps»: medía la pantalla «Grounded!» (pausa). Jugando va a ~322 fps (C9).
- `d24`, `d12`: el bot abre la pausa; es del guion de prueba.

## Candidato 0.3.0

Motor y lanzador compilados desde limpio en la rama, sin IPO ni PGO, tras regenerar el C desde el XBE USA. Es el motor R; los hashes
completos están en `NOTAS_0.3.0.md`. Antes de publicar falta una sesión de juego con este exe: Escape, Battle Royale (una vez),
Theed, Jin'ha, Naboo, menú, cinemáticas y transiciones.
