# Estado de los fallos — versión 0.3.0 (rama `integracion/fusion-20261130`)

Estados: **verificado en juego** · **verificado por prueba aislada** · **compilado** (sin prueba propia) ·
**cambio hecho, pendiente de prueba en el juego** · **abierto** · **descartado**.

Todo lo de aquí está en el código integrado y compila en la rama. Una prueba en juego vale **para el exe en el que se
hizo**: las del motor candidato de 0.3.0 (R) están en «Candidato 0.3.0», al final. Las rutas de evidencia son
relativas a `%LOCALAPPDATA%\ObiWanRecomp-dev` (privado, no se publica).

## Motores citados

| Nombre | SHA-256 de `obiwan_recomp.exe` | Qué es |
|---|---|---|
| F1 | `274e4fab…a7f0` | `Fusion-20261130`: barrido de niveles, capturas, ventana, filtro de sombras |
| F2 | `8a32b8d3…ef6f` | `Fusion-Rendimiento-20261130`: el motor **medido en juego** |
| F3 | `3b165bc7…0483` | `Fusion-Rendimiento-20261130`: empaquetado después, con la caché de superficies |
| F4 | `284ac127…f3e9` | `Fusion-Investigacion-20261130`: última de Codex, IPO+PGO, **verificada con el juego cerrado** |
| **R** | `a179f69d…780c` | candidato 0.3.0: compilado desde limpio el 30-11 en la rama, sin IPO/PGO; sesión de juego el 30-11 (ver «Candidato 0.3.0») |
| C9 | (completo-9, 25-11) | pruebas de Claude: `docs/CLAUDE_rendimiento_y_fallos_2026-11-25.md` y su historial |

## Arreglados

| Nivel / entrada | Síntoma | Cambio | Commit | Motor | Evidencia | Estado |
|---|---|---|---|---|---|---|
| Escape `L02_4` | triángulos rojos | varios paquetes `INLINE_ARRAY` dentro de un `BEGIN/END` (`gpu_tt/kernel/nv2a_pb_exec.c`) | `d0f1206` | F1 | 180 capturas seguidas, cobertura roja mínima 99,965 % en la zona central (`Fusion-20261130\Verificacion-Fusion.json`, `escape_gate_center_color_check`); 66 en `final-visual-escape`; el tester vio la mejora | verificado en juego |
| Jin'ha `L02_1a` y 11 de 27 niveles | pantano plano gris verdoso, rocas blancas; corrupción | `RECOMP_FIX_PB_GET_LIVE` | `a22a812` | C9 | barrido de 27 niveles con `PB_BOUNDS` 0; A/B sin coste de fps (historial de Claude) | verificado en juego |
| `d24` (mucho audio) | ~32 fps | `RECOMP_APU_IDLE_SCAN` (voces apagadas fuera de la exploración) | `5109761` | C9 | 31,6 → ~88 fps (historial de Claude) | verificado en juego; repetir con el candidato y escuchar voz y música |
| WAV de todos los niveles | lecturas de PCM desalineado rechazadas por Windows | `RECOMP_FIX_WAVE_BUFFERED_READ` (`kernel_file.c`) | `d0f1206` | F1 | 26 niveles: 0 fallos de lectura WAV, 0 llamadas indirectas ausentes (`tests_direct_launch`). Los avisos de **creación** de WAV en caché de logs antiguos son otra cosa | verificado en juego |
| `SA_05`, `L05_7` | cierre leyendo `0x84010000` | `RECOMP_FIX_GPU_SURFACE_BOUNDS` (preventivo) | `a22a812` | C9 | 90 s por nivel, 0 FATAL; el aviso nunca saltó, así que la causa exacta no está demostrada | verificado en juego (sin causa) |
| Código traducido | `WBINVD` en `0x0036FF13` sin traducir (56 ejecuciones) | `_mm_mfence` en el generador; ahora antes de escribir `recomp_observed_entries.c` | `d0f1206`, `3a1760c` | candidato | regeneración limpia desde el XBE USA el 30-11: `recomp_0258.c:8118` → `_mm_mfence(); /* wbinvd */` | verificado por prueba aislada |
| Escenas 3D | más envíos de los necesarios | agrupar dibujos con distinto origen de vértices (`RECOMP_FIX_MERGE_VERTEX_OFFSETS`) | `d0f1206` | F4 | `merge-offset-probe.log`: 3 → 2 envíos, misma geometría y barrera; `pb_check.cmd` 9 casos | verificado por prueba aislada |
| `CopyRects` | con 48 superficies ocupadas podía expulsar su propio origen | caché de superficies con origen protegido | `d0f1206` | F3/F4 | `blit-lru-probe.log`; 500 000 consultas coinciden con el recorrido; 4 M búsquedas 219,6 → 19,0 ms (sintético) | verificado por prueba aislada |
| Sombras | filtro suave de 9 muestras | `RECOMP_FIX_SHADOW_PCF4` (4 *gathers*, «rápido», por defecto) | `a22a812` | F1 | 1 048 576 muestras en wrap/clamp/border/mirror, error máx. 4,08·10⁻⁶ (`pcf_shadow_gpu`) | verificado por prueba aislada |
| Sombras L03 | sombra de Obi-Wan despegada de los pies | `ZBIAS_UNITS`, `ZBIAS_SLOPE`, `ZBIAS_FLOAT` | `a22a812` | C9 | Tester: mejora parcial («no tan fuertes») | compilado; mejora parcial en juego |
| Agua L01, L03 | reflejo leído como textura plana | `RECOMP_FIX_CUBE_REFLECT` (cubemaps) | `a22a812` | F1 | `L03_6a`: 3 dibujos con `cube_active 1` (`visual.naboo`), prueba de que se usa la ruta | compilado; falta ver el resultado |
| Varios | texturas de volumen, luz de dos caras, niebla generada | `VOLUME_TEX`, `FF_LIGHT2`, `FF_FOGGEN` | `a22a812` | — | — | compilado |
| Ajustes → juego | dos ventanas | `Obi-Wan.exe` con ventana anfitriona | `d0f1206`, `3a1760c` | F1 | `integrated-royale\windows.json`: 395 muestras, un solo HWND, 3 procesos invitados | verificado en juego (F1); repetir foco, mando, sin bordes, cambio de nivel y vuelta a ajustes |
| Imagen | 16:9, HUD 4:3, menús, vídeos, FOV, distancia | `panoramica.c` y ajustes | `a22a812`, `d0f1206` | F1 | 26 arranques con 4K interno (`internal_4k`) | 4K verificado en juego; falta revisar FOV y distancia en intro, cinemáticas y sombras |
| Entrada | informe USB con reloj grueso (15 ms) | espera de alta resolución | `d0f1206` | F2 | 165/165 informes, mediana 1 ms, p95 4 ms (antes 150/165, 2 ms, 4 ms); no mide mando → pantalla | verificado por prueba aislada |

## Seguimiento de render, 1 de diciembre

Primera tanda en el motor `564ec16e…8fbd`, compilado sin IPO ni PGO. La revisión posterior añade los índices de
texturas y superficies. Todos los cambios de esta sección pasaron pruebas aisladas y quedan pendientes de partida.

| Cambio | Comprobación aislada | Commit |
|---|---|---|
| Superficie presentada | Escrituras RGB, alfa y profundidad sobre dos direcciones y pitches. También se probó el lote pendiente, la ruta sin dibujos y el interruptor de comparación. | `0b3676e` |
| Ampliación de targets | D3D11 WARP con MSAA 4× conservó el rojo escrito por la GPU en el área previa y leyó el área nueva de la memoria invitada. El comportamiento anterior perdía el rojo. | `a5423a2` |
| Reparto de vértices | 6000 lotes en cada modo. El nuevo reparto completó cada vértice una vez, con cuatro hilos y en una prueba en la que solo avanzó el hilo de render. El reparto anterior sirvió de control con cuatro hilos. | `42cc355` |
| Caché y medición HLSL por hilo | Se compiló HLSL real en dos hilos. Cada uno registró su propia compilación. Se serializa la inicialización de la DLL y de la ruta de caché. | `109cfbf` |
| Quién retiene el candado DISPATCH | Hilo que gira con el candado: 20 de 20 muestras nombraron la función y sus dos llamadores; el vigilante imprimió 3 muestras y la liberación. Apagado salvo `RECOMP_FIX_GATE_HOLD_TRACE=1`. | `9d54851` |
| Texturas y superficies en escenas cargadas | El índice de texturas eligió la misma entrada en 1,2 millones de consultas sintéticas. D3D11 WARP comprobó expulsión, actualizaciones y claves de pitch y mip. En 400 000 consultas mixtas, el índice de superficies eligió la misma vista incluso durante las sustituciones. | `82734a3`, `af5a0ec` |

## Abiertos

| Nivel | Síntoma | Qué se sabe | Qué falta |
|---|---|---|---|
| **Jin'ha `L02_1a` (bloqueante)** | al avanzar, la escena 3D queda azul o negra con el HUD visible [R] | 446 volcados negros y 14 azules de 1200 en la tanda histórica. En el vídeo del 1 de diciembre, 1.392 de 5.581 fotogramas tienen el centro negro y HUD visible. El nuevo código usa la dirección de pantalla del XDK si la vista recibió RGB en ese intercambio. También corrige copias entre vistas y tiras de efectos panorámicos. | Comprobado con superficies sintéticas. Queda el tramo del tester con la misma cámara y `RECOMP_RENDER_TRACE` para identificar la ruta de cada ráfaga. |
| Escape `L02_4` | parpadeo ocasional | las 180 capturas anteriores comprueban los triángulos rojos. La selección de color y la conservación del target con MSAA pasaron pruebas aisladas. | repetir con la misma cámara y MSAA. Comparar `GROW_SURFACE_COLOR=0` y revisar órdenes en frames contiguos. Referencias en `barrier-flicker-fxaa/msaa/off`. |
| Jin'ha `L02_1a` | losa translúcida vertical en el agua [R] | sale con y sin `FF_GPU`; parece el reflejo de un tronco | probar `RECOMP_FIX_CUBE_REFLECT=0` o comparar con la Xbox |
| Jin'ha `L02_1a` | bloques pálidos sin textura y fps de 115 a 55–75 [R] | solo con `FF_GPU=1` y simulación a 1000; con los valores del jugador, 120 fps estables | ver si la simulación a 1000 basta para causarlos |
| Sombras | El tester sigue viendo solo la de Obi-Wan con el ajuste a 16 | el log confirma que el límite llegó a la cvar. El juego exige `CastShadows` y un modelo antes de contar al personaje. Se corrigen extensión del mapa, selección de profundidad y conservación del stencil al caer a una muestra. | Medir mapas muestreados y verificar visualmente los personajes en el nivel. |
| Jin'ha `L02_1a` | cascada verde o pixelada (Obi Comp #7) | material en `release-visual-jinha`, `waterfall-capture-a` | mismo ángulo; ver si falla la textura, el shader o la composición |
| Theed `L01_1` | escena blanca o azul hacia los 20 s (pruebas de panorámica) | capturas en `release-visual-theed` a 4K | repetir el recorrido original |
| Naboo `L03_6a` | borde duro del agua frente a la escalera | la ruta del cubemap se ejecuta | F12 en ese punto |
| Naboo | salto sobre el agua | se trata como lógica del juego | reproducción que lo ligue a otro subsistema |
| ¿? | destello de la cinemática inicial antes de un nivel | no reproducido | saber en qué nivel o un vídeo |
| L03 | fallos menores de sombras | mejora parcial | escena fija con `RECOMP_FIX_ZBIAS_FLOAT=0` y `=1` (misma cámara) |
| Vídeos | «ampliar» recorta un 25 % del cuadro 4:3 | «Ajustar» ahora conserva el cuadro completo con la misma clave de perfil. Cambio hecho, pendiente de prueba en el juego (`eaa0a38`, `RECOMP_FIX_MOVIE_SAFE_FIT`) | comparar la misma cinta con subtítulos en 4:3 y 16:9 |
| Menú | 67–98 fps según carga | ver «Menú» | diseño de copia al publicar |
| Combate | ~7–8 ms/frame de CPU del juego en C9 y parones durante la sesión R | el peor frame de R tardó 6418 ms, con 6413 ms en el recorrido. **Revisión de Claude (1-12):** en ese mismo instante `[GATE]` registra una retención del candado DISPATCH de 5708 ms por el hilo 7184, sin punto seguro; la IRQ de audio esperó 5701 ms y el vblank 5707 ms (`cx_s30g_jinha.log`). No es trabajo de render ni de texturas (0 texturas nuevas en ese frame): el render esperaba al juego. `RECOMP_FIX_GATE_HOLD_TRACE=1` (`9d54851`, opcional) muestrea la pila de quien retiene el candado más de 200 ms y nombra la función. Los vértices esperan ahora a los bloques pendientes (`42cc355`) y la medición de shaders se separa por hilo (`109cfbf`). | repetir el tramo con `RECOMP_FIX_GATE_HOLD_TRACE=1` (sin `RECOMP_PROF`) para nombrar la función que retiene el candado; repetir el mismo combate sin volcar BMP y comparar `VERTEX_CHUNK_WAIT=0`. Revisar `[GPUSTALL]`, incluido `vertex_wait`, y contrastar el recorrido frío y su repetición. |
| Entrada a zonas y aparición de enemigos | caídas de fps comunicadas por el tester | los índices de texturas y superficies eliminan recorridos repetidos del render. En Jin'ha, solo uno de 65 avisos `[SLOWFRAME]` del log histórico registró texturas nuevas. | comparar con el candidato anterior en el mismo recorrido y combate. Medir p99 y picos de tiempo de frame, y distinguir `title-main` del hilo de render. |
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
- Ahora hay un camino corto para las marcas satisfechas con la misma aritmética modular. Los lotes pueden
  continuar tras órdenes vacías y conservan sus vértices y constantes. Se quitaron 16 MiB de tabla auxiliar
  para el anillo habitual y su copia temporal. Los ensayos de C y Direct3D comprueban resultados y orden.
  Queda pendiente medir los FPS del menú y del combate en una partida.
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
completos están en `NOTAS_0.3.0.md`.

Sesión de juego del 30-11 con el motor R (arranque por menú con el guardado de pruebas, bot de mando, ventana
1280×960, sin perfil de ajustes). Tiempos solo del proceso del nivel, tras el relanzamiento:

| Nivel | Ajustes de la prueba | Tiempo en nivel | fps | p50 / p99 / máx (ms) | > 33 ms | Imagen | FATAL |
|---|---|---|---|---|---|---|---|
| Escape `L02_4` | `FF_GPU=1`, simulación 1000 | 71 s | 260–500 | 2,9 / 5,6 / 141,7 | 1 | sin triángulos rojos; sombra de Obi-Wan bien | 0 |
| Theed `L01_1` | `FF_GPU=1`, simulación 1000 | 39 s | 50–150 | 6,2 / 21,7 / 101,2 | 5 | el bot muere («Mission Failed»); caídas a ~50 fps en los s 4–5 y 8–10 | 0 |
| Jin'ha `L02_1a` | `FF_GPU=1`, simulación 1000 | 69 s | 115 → 55–75 | 9,1 / 21,3 / 113,3 | 5 | bloques planos verde pálido sin textura tras el árbol; losa translúcida vertical sobre el agua; el tester vio cortes, parpadeos y bajadas | 0 |
| Jin'ha `L02_1a` | **por defecto** (`FF_GPU=0`, simulación 120) | 69 s | 120 estables desde el s 10 | 8,6 / 13,7 / 134,9 | 2 | sin la losa ni los bloques en las capturas, **pero otro encuadre** | 0 |
| Jin'ha `L02_1a` | `FF_GPU=1`, simulación 120 | 69 s | 120 al principio, 85–110 en la 2.ª mitad | 8,7 / 17,3 / 112,3 | 3 | la losa translúcida aparece también; sin bloques pálidos | 0 |
| Jin'ha `L02_1a` | **por defecto**, el tester jugando | 78 s volcados | 40–75 | 14,7 (frames tapados) / 11,1 (buenos) de mediana | — | **pantalla azul o negra con HUD en 460 de 1200 volcados** (del 200 en adelante, al avanzar); también en el vídeo del tester. 40–75 fps con parones de 3–15 fps, no 120 | 0 |
| Naboo `L03_6a` | `FF_GPU=1`, simulación 1000 | 6 s | — | 4,1 / 22,5 / 23,4 | 0 | muy poco tiempo en el nivel | 0 |
| Battle Royale `SA_09` | defecto del arnés | ~3 s | — | 5,9 / 13,7 / 20,0 | 0 | muy poco tiempo en el nivel; ejecutado una sola vez | 0 |

- Estable: 0 FATAL en todo. El arnés de niveles activaba `RECOMP_FIX_FF_GPU=1` (experimental, apagado para el
  jugador) y simulación a 1000.
- Jin'ha, fps: `FF_GPU=1` cuesta fps (85–110 frente a 120 estables con `=0`, ambos a 120) y con simulación a 1000 se
  degrada a 55–75. Con los valores del jugador no hay degradación. `FF_GPU` debe seguir apagado por defecto.
- Jin'ha, losa translúcida: sale con `FF_GPU=1` y con `=0`, así que no es de esa ruta. Empieza justo bajo un tronco y
  lo prolonga: parece el reflejo del tronco en el agua con borde duro (¿`RECOMP_FIX_CUBE_REFLECT`?). Falta comparar
  con `CUBE_REFLECT=0` o con la Xbox. El bot no repite el recorrido, así que los encuadres no coinciden.
- Jin'ha, bloques verde pálido sin textura: solo en la ejecución con simulación a 1000; no salen a 120.
- Jin'ha, pantalla azul/negra (**bloquea la publicación**): con los valores del jugador y el tester avanzando, la escena desaparece bajo un color liso (azul, azul oscuro o negro) con el HUD visible, en rachas. Esos frames son más lentos (mediana 14,7 ms frente a 11,1 y recorrido de órdenes 10,1 frente a 6,7 ms) y caen en los tramos con más lotes de dibujo. Las capturas dejan abierta tanto una capa dibujada tarde como una selección incorrecta de superficie. Theed tenía un síntoma parecido («escena blanca o azul»).
- Sombras: solo Obi-Wan tiene sombra porque `sombras_personajes` vale 1 por defecto y la prueba no carga perfil.
- Falta: Naboo y Battle Royale jugados de verdad, menú, cinemáticas, transiciones y el flujo de una ventana
  (`Obi-Wan.exe`: ajustes → juego → ajustes).
