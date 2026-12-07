# Star Wars: Obi-Wan for Windows · 0.5.0 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO; for Spanish,
French, German or Italian you also need that country's PAL ISO.

## English

### First of all: thank you, leonkyo2-png

This release is built on **leonkyo2-png**'s reports. In one week he opened #4, #6, #7, #8 and #9, each with
screenshots, careful updates and retests: voices only in the left speaker during cutscenes, no surround, music
cutting out in the first training fight, a two-minute freeze after the train, strange widescreen menus. Reports like
these are what turn a port into a good port. **leonkyo2-png, you're a legend. Thank you!**

Thanks also to **Matrooper** for confirming on #4 that the controller now works (with a video), to
**fransisigoswho** for the install and HUD reports (#1, #3) and to **mrdeathjr28** for the Linux request (#5).

### Languages: Spanish, French, German and Italian

- The PAL voices and text can now be used. Install as usual with your USA ISO, then in the settings tool
  (`Obi-Wan.exe`) go to **Language → Import ISO…**, import your PAL ISO and choose the edition on that page. The ISO
  is only read.
- **Spanish**: played by the maintainer; voices and text work.
- **French, German and Italian**: set up exactly like Spanish (same USA code, data and language from their ISO) and
  checked without playing: 181 offline checks pass (edition detection, Xbox language id, launcher), and their data was
  compared with the USA disc (no missing files, no new audio formats; the 26 menu files that differ only change
  text). **They have not been played yet**, so please report anything odd in those languages.
- Identical files are shared between editions with hard links, so a second language takes about 660 MB instead of
  another full copy.
- The Europe ISO is English only and is not needed.

### Reported bugs

| Issue | Report | What 0.5.0 does | Status |
|---|---|---|---|
| [#6](https://github.com/The128ReBits/obiwan-pc-port/issues/6) | Cutscene voices only on the left; no surround | The audio mixer was stereo only: even Xbox speaker channels went left, odd ones right, and the centre channel (voices) is even. Now the six Xbox speaker channels go to front left/right, centre, LFE and rear left/right. If Windows reports a surround device, XAudio2 opens a 5.1 stream; on stereo, centre and LFE go to both sides. `RECOMP_AUDIO_LAYOUT=5.1` or `estereo` forces a layout. | Fixed in code, audio unit tests updated. **Please confirm on 5.1/7.1 speakers** |
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8) | Music cutting out in the first training fight | Each buffer of a streamed sound now gets its own "finished" notification; before, one flag per voice could lose one, which can starve the music stream | Probable cause fixed; **not confirmed in game** |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | ~2 minute freeze after the train in level 1 | It happened once and not on the retry. Xbox wait timeouts now round up, handle extreme values and can never become "wait forever" by accident; frame waits yield to other threads instead of oversleeping; the log now times the hand-off between windows. The folder for audio cache markers is created before the first audio copy | **Not reproduced, so not claimed as fixed.** If it happens again, use *Play and measure* (below) and attach the report |
| [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | Strange widescreen menu and intro | Menus and the intro now keep the complete 4:3 picture on widescreen, unless you choose wide menus; "stretch" only affects menus when menus are set to wide | Fixed in code; **please confirm** |
| [#4](https://github.com/The128ReBits/obiwan-pc-port/issues/4) | Controller not working in game | Fixed in 0.4.5 (confirmed by Matrooper). 0.5.0 adds fallbacks: if Raw Input can't start, the keyboard still works through window messages; SDL2 pads take the ports XInput leaves empty; a `gamecontrollerdb.txt` next to the exe adds mappings | Fixed |
| [#3](https://github.com/The128ReBits/obiwan-pc-port/issues/3) | HUD scaling at 4K | HUD fixes in 0.4.5 | Waiting for a retest |
| [#5](https://github.com/The128ReBits/obiwan-pc-port/issues/5) | Linux / AppImage | Not in this version | Open |

### New: *Play and measure* tells you what limits your FPS

Optimizations measured on test frames don't always show up in a real game. This release adds a diagnostic mode so
a real session says what is holding the FPS back, instead of guessing.

- Start the game with **Play and measure** (settings tool). It is **off** in a normal *Play*.
- Once per second the log gets a line with FPS, frame times, stutters, time spent in the render thread, `Present`,
  shader compiles, GPU time (timestamp queries), CPU per thread with names, game waits on the GPU, and VRAM. Each
  second gets a verdict: frame cap, vsync, GPU, shaders, game CPU, render thread, waits or no picture.
- When you close the game, the launcher writes **`informe-<date>.txt`** next to the log in
  `%LOCALAPPDATA%\ObiWanRecomp-dev\logs`. It says what limited the FPS and for what share of the time, what to try
  (lower scale or MSAA only if the graphics card is the limit), the slowest seconds, the biggest stutters, frames over
  100 ms with their cause, and the log warnings grouped, with lines that look like errors but are normal counted
  apart. **It contains no paths from your PC**, so you can attach it to an issue as is. (It's written in Spanish for
  now.)

### Performance

- **No FPS promise.** Everything below was measured offline, on a synthetic frame with 1,900 draws, not in a real
  game. If your FPS don't change, something else is probably the limit (the graphics card at high internal
  resolution and MSAA, the frame cap, or the game's own CPU code). *Play and measure* will say which.
- Render thread work per draw, cut in six places, each behind a `RECOMP_FIX_*` switch (`=0` restores the old code):
  - methods that the software path doesn't use are remembered and skipped; vertex array registers take a fast path
    (render thread time on the test frame **−13.7 %**);
  - the vertex program isn't compared again if it hasn't been written (2.5–14× faster per draw);
  - texture lookups use a hash index instead of a linear search (up to 29× faster);
  - strip and quad indices are expanded with SSE2 (up to 7.3× faster);
  - switching back to a vertex program already seen is remembered (18–126× faster).
  - The four new ones together: −3.8 % on the test frame, within the noise; their functions were ≈ 8 % of that frame.
- Packed 11:11:10 normals are decoded on the GPU, 16-bit indices are unpacked with SSE2, and the BlockRes snapshot is on
  by default.
- Every change produces identical output with its switch at 0 and at 1 (hashes of the picture, draws, buffers and
  state, on WARP and on an RTX 5070 Ti, 4:3 and 16:9). A randomized self-test compares each fast path with the code it
  replaces, and 11 deliberately broken versions are all caught.

### Stability

- No crash if a colour or depth surface points outside mapped memory (`RECOMP_FIX_GPU_SURFACE_MAPPED`).
- If the renderer can't create its basic objects (video memory, driver reset), the game falls back to the software
  renderer instead of crashing or drawing black (`RECOMP_FIX_GPU_INIT_CHECK`).
- After losing the graphics device mid-game, software frames reach the window again and the "device lost" line no
  longer repeats every frame (`RECOMP_FIX_GPU_LOST_WINDOW`).
- Point and line batches (not implemented yet) leave one warning in the log instead of disappearing silently.
- F7 pause: the pause state follows the settings window even if two messages cross, and the first key press after
  Alt+Tab is kept.

### What about DirectX 12?

It was worth investigating, and the answer is "not now". An offline probe compiled the renderer's shaders for
Direct3D 12 unchanged and built all 18 pipelines on WARP and on an RTX 5070 Ti. But the Direct3D 11 calls are only
about 9–11 % of the render thread's time, and each new D3D12 pipeline costs 3.4–4.4 ms to create (visible stutter)
where D3D11 needs about 0.004 ms. The time goes into our own per-draw CPU work, and that is what 0.5.0 optimizes.

### Testing

- Maintainer: played in Spanish.
- Automated, without opening the game: renderer harness (identical output for every switch, 61 of 67 cases, the 6
  failures being the known points/lines ones, device loss, and fault sweeps of 128 + 176 + 54 runs per device with
  0 crashes); Jin'ha and BlockRes tests 83 PASS; diagnostics and report 100 PASS; editions 181 PASS.
- **Not tested yet:** French, German and Italian in game; 5.1/7.1 speakers; the fixes for #7, #8 and #9 in game.

### Credits

Thanks to **leonkyo2-png**, **Matrooper**, **fransisigoswho** and **mrdeathjr28**. Built on the work of **soltros**
(obiwan-recomp), **sp00nz** (xboxrecomp) and the TooTawersRecomp renderer.

*P.S.* This month I decided to get a **Claude Code Max** subscription, to improve this port and many more projects
faster. That means more releases, more often, for all of us to enjoy.

## Español

### Lo primero: gracias, leonkyo2-png

Esta versión está hecha sobre los reportes de **leonkyo2-png**. En una semana abrió los #4, #6, #7, #8 y #9, cada uno
con capturas, actualizaciones y pruebas repetidas: voces solo por el altavoz izquierdo en las cinemáticas, sin sonido
envolvente, música que se corta en el primer combate de entrenamiento, un parón de dos minutos después del tren,
menús raros en panorámico. Reportes así son los que convierten un port en un buen port. **leonkyo2-png, eres un
crack. ¡Gracias!**

Gracias también a **Matrooper** por confirmar en el #4 que el mando ya funciona (con vídeo), a **fransisigoswho** por
los reportes de instalación y del HUD (#1, #3) y a **mrdeathjr28** por la petición de Linux (#5).

### Idiomas: castellano, francés, alemán e italiano

- Ya se pueden usar las voces y textos PAL. Instala como siempre con tu ISO USA y luego, en el configurador
  (`Obi-Wan.exe`), ve a **Idioma → Importar ISO…**, importa tu ISO PAL y elige la edición en esa página. La ISO solo
  se lee.
- **Castellano**: jugado por el mantenedor; voces y textos funcionan.
- **Francés, alemán e italiano**: preparados igual que el castellano (mismo código USA, datos e idioma de su ISO) y
  comprobados sin jugar: 181 comprobaciones offline correctas (reconocer la edición, id de idioma de la Xbox,
  lanzador), y sus datos comparados con el disco USA (no falta ningún archivo, ningún formato de audio nuevo; los 26
  archivos de menú que cambian solo cambian texto). **Todavía no se han jugado**: si veis algo raro en esos idiomas,
  reportadlo.
- Los archivos idénticos se comparten entre ediciones con enlaces duros: un segundo idioma ocupa unos 660 MB, no
  otra copia entera.
- La ISO Europa está solo en inglés y no hace falta.

### Fallos reportados

| Issue | Reporte | Qué hace la 0.5.0 | Estado |
|---|---|---|---|
| [#6](https://github.com/The128ReBits/obiwan-pc-port/issues/6) | Voces de cinemática solo por la izquierda; sin envolvente | El mezclador era solo estéreo: los canales de altavoz pares de la Xbox iban a la izquierda y los impares a la derecha, y el central (las voces) es par. Ahora los seis canales van a delantero izq./der., central, LFE y trasero izq./der. Si Windows dice que el dispositivo es envolvente, XAudio2 abre 5.1; en estéreo, central y LFE van a los dos lados. `RECOMP_AUDIO_LAYOUT=5.1` o `estereo` lo fuerza. | Arreglado en el código, pruebas de audio actualizadas. **Falta confirmarlo con altavoces 5.1/7.1** |
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8) | La música se corta en el primer combate de entrenamiento | Cada búfer de un sonido en streaming tiene ahora su propio aviso de «terminado»; antes, un solo indicador por voz podía perder uno y dejar la música sin datos | Causa probable arreglada; **sin confirmar jugando** |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | Parón de unos 2 minutos después del tren del nivel 1 | Pasó una vez y no al repetir. Las esperas de la Xbox redondean hacia arriba, aceptan valores extremos y ya no pueden convertirse por error en «esperar para siempre»; las esperas de fotograma ceden a otros hilos en vez de pasarse; el log mide el relevo entre ventanas. La carpeta de marcadores de la caché de audio se crea antes de la primera copia | **No reproducido, así que no se da por arreglado.** Si vuelve a pasar, usa *Jugar y medir* (abajo) y adjunta el informe |
| [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | Menú e intro raros en panorámico | Los menús y la intro conservan la imagen 4:3 completa en panorámico, salvo que elijas menús anchos; «estirar» solo afecta a los menús si están en ancho | Arreglado en el código; **falta confirmarlo** |
| [#4](https://github.com/The128ReBits/obiwan-pc-port/issues/4) | El mando no funciona en partida | Arreglado en la 0.4.5 (lo confirmó Matrooper). La 0.5.0 añade respaldos: si Raw Input no arranca, el teclado sigue por los mensajes de la ventana; los mandos SDL2 ocupan los puertos que XInput deja libres; un `gamecontrollerdb.txt` junto al exe añade mapeos | Arreglado |
| [#3](https://github.com/The128ReBits/obiwan-pc-port/issues/3) | Escalado del HUD a 4K | Arreglos del HUD en la 0.4.5 | Esperando que se vuelva a probar |
| [#5](https://github.com/The128ReBits/obiwan-pc-port/issues/5) | Linux / AppImage | No entra en esta versión | Abierto |

### Nuevo: *Jugar y medir* te dice qué limita tus FPS

Las optimizaciones medidas en fotogramas de prueba no siempre se notan en una partida real. Esta versión añade un modo
de diagnóstico para que una partida real diga qué sujeta los FPS, sin adivinar.

- Arranca con **Jugar y medir** (configurador). En *Jugar* normal está **apagado**.
- Cada segundo el log recibe una línea con FPS, tiempos de fotograma, tirones, tiempo del hilo de render, `Present`,
  compilación de shaders, tiempo de GPU (consultas de timestamp), CPU por hilo con nombre, esperas del juego a la GPU y
  VRAM. Cada segundo lleva un veredicto: tope de FPS, vsync, GPU, shaders, CPU del juego, hilo de render, esperas o
  sin imagen.
- Al cerrar el juego, el lanzador escribe **`informe-<fecha>.txt`** junto al log, en
  `%LOCALAPPDATA%\ObiWanRecomp-dev\logs`. Dice qué limitó los FPS y durante qué parte del tiempo, qué probar (bajar
  escala o MSAA solo si la tarjeta es el límite), los segundos más lentos, los tirones más grandes, los fotogramas de
  más de 100 ms con su causa y los avisos del log agrupados, con las líneas que parecen errores pero son normales
  contadas aparte. **No lleva rutas de tu PC**, así que se puede adjuntar tal cual en una issue.

### Rendimiento

- **No se prometen FPS.** Todo lo de abajo se midió offline, en un fotograma sintético de 1.900 draws, no en partida.
  Si tus FPS no cambian, lo más probable es que el límite esté en otra parte (la tarjeta con resolución interna y MSAA
  altos, el tope de FPS o el propio código del juego en la CPU). *Jugar y medir* dirá cuál.
- Trabajo por draw del hilo de render, recortado en seis sitios, cada uno con su interruptor `RECOMP_FIX_*` (`=0`
  vuelve al código anterior):
  - se recuerdan y se saltan los métodos que no usa la ruta software; los registros de vertex arrays van por una vía
    rápida (tiempo del hilo de render en el fotograma de prueba: **−13,7 %**);
  - el programa de vértices no se vuelve a comparar si no se ha escrito (2,5–14× más rápido por draw);
  - la búsqueda de texturas usa un índice hash en vez de recorrer la lista (hasta 29× más rápida);
  - los índices de strips y quads se expanden con SSE2 (hasta 7,3× más rápido);
  - volver a un programa de vértices ya visto se recuerda (18–126× más rápido).
  - Las cuatro nuevas juntas: −3,8 % en el fotograma de prueba, dentro del ruido; sus funciones eran ≈ 8 % de ese
    fotograma.
- Las normales empaquetadas 11:11:10 se decodifican en la GPU, los índices de 16 bits se desempaquetan con SSE2 y el
  snapshot de BlockRes va activado por defecto.
- Cada cambio da exactamente la misma salida con su interruptor a 0 y a 1 (hashes de la imagen, los draws, los búferes
  y el estado, en WARP y en una RTX 5070 Ti, a 4:3 y 16:9). Una autoprueba aleatoria compara cada vía rápida con el
  código al que sustituye, y se detectan las 11 versiones estropeadas a propósito.

### Estabilidad

- Sin cierre si una superficie de color o de profundidad apunta fuera de la memoria mapeada
  (`RECOMP_FIX_GPU_SURFACE_MAPPED`).
- Si el renderer no puede crear sus objetos básicos (memoria de vídeo, reinicio del driver), pasa al renderer software
  en vez de cerrarse o dibujar en negro (`RECOMP_FIX_GPU_INIT_CHECK`).
- Si se pierde la tarjeta gráfica en mitad de la partida, los fotogramas software vuelven a llegar a la ventana y la
  línea «device lost» ya no se repite en cada fotograma (`RECOMP_FIX_GPU_LOST_WINDOW`).
- Los lotes de puntos y líneas (aún sin implementar) dejan un aviso en el log en vez de desaparecer sin decir nada.
- Pausa de F7: el estado de pausa sigue a la ventana de ajustes aunque se crucen dos mensajes, y se conserva la primera
  tecla después de Alt+Tab.

### ¿Y DirectX 12?

Valió la pena investigarlo, y la respuesta es «ahora no». Una sonda offline compiló los shaders del renderer para
Direct3D 12 sin cambios y creó sus 18 pipelines en WARP y en una RTX 5070 Ti. Pero las llamadas a Direct3D 11 son solo
un 9–11 % del tiempo del hilo de render, y cada pipeline nuevo de D3D12 tarda 3,4–4,4 ms en crearse (un tirón visible)
cuando en D3D11 cuesta unos 0,004 ms. El tiempo se va en nuestro propio trabajo de CPU por draw, y eso es lo que
optimiza la 0.5.0.

### Pruebas

- Mantenedor: jugado en castellano.
- Automáticas, sin abrir el juego: harness del renderer (misma salida con cada interruptor, 61 de 67 casos, los 6
  fallos son los conocidos de puntos y líneas, pérdida del dispositivo y barridos de fallos de 128 + 176 + 54
  ejecuciones por dispositivo con 0 cierres); pruebas de Jin'ha y BlockRes 83 PASS; diagnóstico e informe 100 PASS;
  ediciones 181 PASS.
- **Pendiente de probar:** francés, alemán e italiano jugando; altavoces 5.1/7.1; los arreglos de #7, #8 y #9 en
  partida.

### Créditos

Gracias a **leonkyo2-png**, **Matrooper**, **fransisigoswho** y **mrdeathjr28**. Basado en el trabajo de **soltros**
(obiwan-recomp), **sp00nz** (xboxrecomp) y el renderer de TooTawersRecomp.

*P. D.* Este mes he decidido comprarme una suscripción **Claude Code Max** para mejorar este port y muchos más
proyectos de forma más rápida. Eso significa más lanzamientos, más a menudo, para que todos podamos disfrutarlos.

---

<sub>[Ko-fi](https://ko-fi.com/the128rebits) · [Patreon](https://www.patreon.com/The128ReBits)</sub>
