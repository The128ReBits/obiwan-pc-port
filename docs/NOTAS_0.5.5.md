# Star Wars: Obi-Wan for Windows · 0.5.5 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO; for Spanish,
French, German or Italian you also need that country's PAL ISO.

## English

Fixes for everything reported in the Jin'ha swamp, the intro's edges, and the game's own reverb and sound effects,
which the port did not play until now.

### 1. Thank you, leonkyo2-png

Every graphics fix in this version comes from **leonkyo2-png**'s reports from the Jin'ha swamp (#13 to #16) and the
intro (#9), with captures that showed exactly where to look. **Leo, thank you!**

### 2. Fixed

| Issue | Report | What 0.5.5 does | Status |
|---|---|---|---|
| [#13](https://github.com/The128ReBits/obiwan-pc-port/issues/13) | The HUD stretches to 16:9 when facing the tree at the start of Jin'ha | In the swamp the game leaves a small texture from the water reflection bound while it draws the HUD, which threw off the check that keeps the HUD at 4:3 width. That check now ignores small render targets (`RECOMP_FIX_HUD_SMALL_RT`) | Fixed; **please confirm** |
| [#14](https://github.com/The128ReBits/obiwan-pc-port/issues/14) | Straight lines across the water | At higher internal resolutions the first row and column of the water-effect textures were left unpainted. The port now rounds pixel positions to 1/16 of a pixel, as the Xbox GPU does (`RECOMP_FIX_SUBPIXEL_SNAP`) | Fixed; **please confirm** |
| [#16](https://github.com/The128ReBits/obiwan-pc-port/issues/16) | No falling rain | The rain is a batch of 10,000 "point" particles, and the port did not draw points at all. They are now drawn as sprites (`RECOMP_FIX_POINTS`) | Fixed; **please confirm** |
| [#15](https://github.com/The128ReBits/obiwan-pc-port/issues/15) | The waterfalls are missing (their sound plays) | The waterfalls are particle batches of the same kind as the rain and use the same new drawing code. My own test run did not reach them | Should be fixed; **please confirm** |
| [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | Intro: blurred side panels and a thin line on the left | The LucasArts logo now has plain black sides (`RECOMP_FIX_LOGO_PLAIN`), and the first column and row of the picture are painted at high internal resolution, which removes the line on the left and along the top (`RECOMP_FIX_PRESENT_EDGE`) | Fixed; **please confirm** |
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8), [#12](https://github.com/The128ReBits/obiwan-pc-port/issues/12) | Music and Saesee Tiin's lines cutting out | Fixed in 0.5.2 and confirmed by Leo | Fixed |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | The game froze after the first level | I played the opening ~3 minutes of 23 of the 27 levels, one after another, without a single freeze, hang or crash. I still can't reproduce it. If it happens to you, use *Play and measure* and attach the report | **Not claimed as fixed** |

Every fix has a `RECOMP_FIX_*=0` switch that brings back the old behaviour, for comparison.

### 3. The game's reverb and sound effects

The Xbox sound chip has a programmable effects processor (a DSP), and the game uploads Microsoft's standard effects
program to it: reverb, room acoustics (I3DL2) and speaker crosstalk. Until now the port skipped that processor and
played the mix dry. 0.5.5 emulates it, using the DSP56300 core from [xemu](https://github.com/xemu-project/xemu) plus
the instructions this game needs that xemu's core did not have.

- Measured in game: the speakers keep the level of the dry mix, the reverb is added on top, and no sample clips.
- Cost: on the test PC, with nothing else running, 0.41–0.60 ms of CPU for each 0.67 ms of audio (60–90% of one core).
  The game checks every 10 seconds: if the sound work (voices plus effects) averages over 0.60 ms per block twice in a
  row, or if the sound card runs out of sound 3 or more times in each of two 10-second windows, it turns the effects
  off by itself and keeps playing the dry mix (`RECOMP_FIX_APU_DSP_DRY=0` keeps them on). Until then a busy PC can
  stutter for those 20 seconds. With the CPU at 90% on other programs the test PC got there, and the effects went off
  after about 20 seconds with no more cuts afterwards.
- New option in the settings tool: **Audio → Sound effects (reverb)**. *No* gives you the 0.5.2 sound
  (`RECOMP_FIX_APU_DSP=0`).
- The sound chip's last stage (the encoder used for Dolby Digital output) stays off: the PC plays the mix directly.

### 4. More fixes found by going through the code

Nobody reported these. They came from a full review of the port's code, compared against the Xbox hardware, xemu and
the fixes other people have sent to xboxrecomp. Each one has its switch.

**Stability and loading**
- A lock the game takes with "try" and releases normally could stay held for good: the two used different tables
  (`RECOMP_FIX_CS_TRY_UNIFIED`, from upstream #379).
- The game's clock could jump ahead and then go backwards if two threads read it for the first time at once
  (`RECOMP_FIX_TSC_INIT_ONCE`).
- Memory the game marks read-only is made writable again when it is freed; reusing it could crash
  (`RECOMP_FIX_CONTIG_PROTECT`, upstream #337). Each finished thread now frees its own block (`RECOMP_FIX_TIB_FREE`).
- All read-only files are read through the Windows cache, not only the music: fewer stalls while loading and while
  Jin'ha streams data (`RECOMP_FIX_RO_BUFFERED_READ`, upstream #366).
- Saves on a network drive are found again (`RECOMP_FIX_DIR_UNC`). Install and save folders with accents or other
  non-English letters work.
- Linux (Wine/Proton): the game's memory is reserved the way Wine needs, automatically (upstream #416;
  `RECOMP_WIN_PLACEHOLDER=0` turns it off).

**Graphics**
- Edges of the screen and of each draw are clipped the way the Xbox does (`RECOMP_FIX_WINDOW_CLIP`), and flat-shaded
  models use the right vertex colour (`RECOMP_FIX_FLAT_SHADE`).
- The final colour stage reads its own two constants, as on the Xbox (`RECOMP_FIX_FINAL_COMB_CONST`); 16-bit surfaces
  are cleared to the right colour instead of a tinted one (`CLEAR16_PACKED`, from upstream #346).
- Fog no longer turns infinite on some surfaces (`RECOMP_FIX_FOG_INF_GENERIC`). Texture modes the game can use,
  clip-plane and bump mapping, are now drawn (`TEX_CLIPPLANE`, `TEX_BUMPENV`, `TEX_ADDRESS_P`).
- Fixed-function models and the lights drawn over them line up to the last bit, so they no longer flicker against each
  other (`RECOMP_FIX_FF_RCC`, upstream #372).
- If the graphics card is lost mid-game (driver reset), the backup software renderer now draws depth bias, stencil,
  rain points and near clipping correctly (`SW_ZBIAS`, `SW_ZS_ORDER`, `SW_POINTS`, `SW_NEAR_CLIP`; the last from
  upstream #394).

**Sound**
- The reverb unit's second processor stops itself if it keeps overrunning, instead of slowing the mix.
- Waiting for the game to release a locked voice is capped at 0.25 ms per sound block, and a voice that stays locked
  is skipped until it is released, so one stuck voice can no longer starve the mix.
- Optional higher-quality resampling: `RECOMP_APU_RESAMPLER=sinc` (upstream #407). The default stays as it was.
- Optional: a music stream whose next buffer comes in the "other" slot no longer waits forever
  (`RECOMP_APU_SSL_ADVANCE=1`, upstream #342).

**Controls**
- A pad seen by both XInput and SDL counts once, and each pad keeps its player slot when another is plugged in or
  removed (`RECOMP_FIX_SDL_DEDUP_BACKEND`, `RECOMP_FIX_SDL_KEEP_SLOT`). Vibration stops when you pause.
- With keyboard and mouse, Alt no longer opens the window menu and freezes the game (from upstream #405;
  `RECOMP_FIX_NO_KEYMENU=0` brings it back). Alt+Enter and Alt+F4 still work.

**Installer and settings tool**
- The installer checks the ISO before it touches the game folder, so a wrong ISO no longer leaves an update half done
  (new files with the old game). A leftover `OBIWAN_RUNTIME_DIR` variable no longer sends the game elsewhere.
- Save backups include saves still kept in the game folder by old installs; a backup is only listed once it is
  complete, and restoring copies first and swaps only at the end, so a failure leaves your saves as they were.
- Only one game can run on the same save folder at a time. A custom save folder is created if it doesn't exist.

### Testing

- Maintainer: Jin'ha's HUD, water, rain and the intro checked in captures; the reverb measured channel by channel
  and in recorded audio (no clipped samples); 23 levels started and played ~3 minutes each, automated.
  After the section 4 fixes, Jin'ha played again for 4 minutes, twice (no errors in the log, frames checked:
  fog, rain, water reflection and floors without flicker).
- Automated: the nine APU test suites, including a new check of the sound processor's doorbell handling and a new
  check that a sound stream moves on to the next list instead of going silent (#342); the offline renderer test
  after a lost graphics device, with the section 4 graphics fixes on and off.
- **Not tested yet:** the waterfalls (#15) and the other fixes by the person who reported them; the reverb by ear on
  many PCs; French, German and Italian in game.

### Support and links

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (video of the port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): this port and my other mods.

Built on the work of **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp), the **xemu** project (sound chip and its
DSP, from Hatari/ARAnyM) and the TooTawersRecomp renderer. Thanks also to everyone who sent the xboxrecomp pull
requests this version adapts: #337, #342, #346, #366, #372, #379, #394, #405, #407 and #416.

## Español

Arreglos para todo lo reportado en el pantano de Jin'ha, los bordes de la introducción, y la reverb y los efectos de
sonido del propio juego, que el port no reproducía hasta ahora.

### 1. Gracias, leonkyo2-png

Todos los arreglos gráficos de esta versión salen de los reportes de **leonkyo2-png** desde el pantano de Jin'ha
(#13 a #16) y la introducción (#9), con capturas que mostraban exactamente dónde mirar. **¡Leo, gracias!**

### 2. Arreglado

| Issue | Reporte | Qué hace la 0.5.5 | Estado |
|---|---|---|---|
| [#13](https://github.com/The128ReBits/obiwan-pc-port/issues/13) | El HUD se estira a 16:9 al mirar el árbol al empezar Jin'ha | En el pantano el juego deja puesta una textura pequeña del reflejo del agua mientras dibuja el HUD, y eso confundía la comprobación que mantiene el HUD a 4:3. Ahora esa comprobación ignora los render targets pequeños (`RECOMP_FIX_HUD_SMALL_RT`) | Arreglado; **falta confirmarlo** |
| [#14](https://github.com/The128ReBits/obiwan-pc-port/issues/14) | Líneas rectas en el agua | A resoluciones internas altas la primera fila y columna de las texturas del efecto del agua se quedaban sin pintar. Ahora el port redondea las posiciones a 1/16 de píxel, como la GPU de la Xbox (`RECOMP_FIX_SUBPIXEL_SNAP`) | Arreglado; **falta confirmarlo** |
| [#16](https://github.com/The128ReBits/obiwan-pc-port/issues/16) | No cae la lluvia | La lluvia es un lote de 10.000 partículas de tipo "punto", y el port no dibujaba puntos. Ahora se dibujan como sprites (`RECOMP_FIX_POINTS`) | Arreglado; **falta confirmarlo** |
| [#15](https://github.com/The128ReBits/obiwan-pc-port/issues/15) | Faltan las cascadas (su sonido sí suena) | Las cascadas son lotes de partículas del mismo tipo que la lluvia y usan el mismo dibujo nuevo. Mi prueba no llegó hasta ellas | Debería estar arreglado; **falta confirmarlo** |
| [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | Introducción: paneles laterales borrosos y una línea fina a la izquierda | El logo de LucasArts tiene ahora los lados en negro liso (`RECOMP_FIX_LOGO_PLAIN`), y la primera columna y fila de la imagen se pintan a resolución interna alta, lo que quita la línea de la izquierda y la de arriba (`RECOMP_FIX_PRESENT_EDGE`) | Arreglado; **falta confirmarlo** |
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8), [#12](https://github.com/The128ReBits/obiwan-pc-port/issues/12) | La música y las frases de Saesee Tiin se cortaban | Arreglado en la 0.5.2 y confirmado por Leo | Arreglado |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | El juego se congeló después del primer nivel | Jugué los primeros ~3 minutos de 23 de los 27 niveles, uno tras otro, sin ni un parón, cuelgue ni cierre. Sigo sin poder reproducirlo. Si te pasa, usa *Jugar y medir* y adjunta el informe | **No se da por arreglado** |

Cada arreglo tiene su interruptor `RECOMP_FIX_*=0` que vuelve al comportamiento anterior, para comparar.

### 3. La reverb y los efectos de sonido del juego

El chip de sonido de la Xbox tiene un procesador de efectos programable (un DSP), y el juego le carga el programa de
efectos estándar de Microsoft: reverb, acústica de salas (I3DL2) y cruce entre altavoces. Hasta ahora el port se
saltaba ese procesador y sonaba la mezcla en seco. La 0.5.5 lo emula, con el núcleo DSP56300 de
[xemu](https://github.com/xemu-project/xemu) más las instrucciones que usa este juego y que a ese núcleo le faltaban.

- Medido jugando: los altavoces mantienen el nivel de la mezcla en seco, la reverb se suma encima y no se recorta
  ninguna muestra.
- Coste: en el PC de pruebas, sin nada más abierto, 0,41–0,60 ms de CPU por cada 0,67 ms de audio (60–90 % de un
  núcleo). El juego lo mide cada 10 segundos: si el sonido (voces y efectos) pasa de 0,60 ms por bloque de media dos
  veces seguidas, o si la tarjeta de sonido se queda sin sonido 3 o más veces en cada una de dos ventanas de 10
  segundos, quita los efectos solo y sigue con la mezcla en seco (`RECOMP_FIX_APU_DSP_DRY=0` los mantiene). Hasta
  entonces, en un PC ocupado puede haber cortes durante esos 20 segundos. Con la CPU al 90 % por otros programas, el PC
  de pruebas llegó a ese punto y los efectos se apagaron a los ~20 segundos, sin más cortes después.
- Opción nueva en el configurador: **Audio → Efectos de sonido (reverb)**. *No* deja el sonido de la 0.5.2
  (`RECOMP_FIX_APU_DSP=0`).
- La última etapa del chip (el codificador para salida Dolby Digital) sigue apagada: el PC reproduce la mezcla
  directamente.

### 4. Más arreglos encontrados revisando el código

Nadie los había reportado. Salen de una revisión completa del código del port, comparándolo con el hardware de la
Xbox, con xemu y con los arreglos que otras personas han mandado a xboxrecomp. Cada uno tiene su interruptor.

**Estabilidad y carga**
- Un bloqueo que el juego toma con "try" y suelta de forma normal podía quedarse cogido para siempre: los dos usaban
  tablas distintas (`RECOMP_FIX_CS_TRY_UNIFIED`, de upstream #379).
- El reloj del juego podía adelantarse y luego ir hacia atrás si dos hilos lo leían por primera vez a la vez
  (`RECOMP_FIX_TSC_INIT_ONCE`).
- La memoria que el juego marca como solo lectura vuelve a ser escribible al liberarse; reutilizarla podía cerrar el
  juego (`RECOMP_FIX_CONTIG_PROTECT`, upstream #337). Cada hilo que termina libera su propio bloque
  (`RECOMP_FIX_TIB_FREE`).
- Todos los archivos de solo lectura se leen con la caché de Windows, no solo la música: menos tirones al cargar y
  mientras Jin'ha carga datos sobre la marcha (`RECOMP_FIX_RO_BUFFERED_READ`, upstream #366).
- Las partidas en una unidad de red vuelven a encontrarse (`RECOMP_FIX_DIR_UNC`). Funcionan las carpetas de instalación
  y de partidas con tildes, eñes u otras letras.
- Linux (Wine/Proton): la memoria del juego se reserva como Wine la necesita, automáticamente (upstream #416;
  `RECOMP_WIN_PLACEHOLDER=0` lo apaga).

**Gráficos**
- Los bordes de la pantalla y de cada dibujo se recortan como en la Xbox (`RECOMP_FIX_WINDOW_CLIP`), y los modelos con
  sombreado plano usan el color de vértice correcto (`RECOMP_FIX_FLAT_SHADE`).
- La última etapa de color lee sus dos constantes propias, como en la Xbox (`RECOMP_FIX_FINAL_COMB_CONST`); las
  superficies de 16 bits se borran con el color correcto y no con uno teñido (`CLEAR16_PACKED`, de upstream #346).
- La niebla ya no se vuelve infinita en algunas superficies (`RECOMP_FIX_FOG_INF_GENERIC`). Se dibujan los modos de
  textura que el juego puede usar, planos de recorte y bump mapping (`TEX_CLIPPLANE`, `TEX_BUMPENV`, `TEX_ADDRESS_P`).
- Los modelos de función fija y las luces que se dibujan encima coinciden hasta el último bit, así que ya no parpadean
  entre sí (`RECOMP_FIX_FF_RCC`, upstream #372).
- Si la tarjeta gráfica se pierde a mitad de partida (reinicio del driver), el renderer por software de reserva dibuja
  bien el desplazamiento de profundidad, el stencil, los puntos de la lluvia y el recorte cercano (`SW_ZBIAS`,
  `SW_ZS_ORDER`, `SW_POINTS`, `SW_NEAR_CLIP`; el último de upstream #394).

**Sonido**
- El segundo procesador de la unidad de reverb se para solo si se pasa de tiempo una y otra vez, en vez de frenar la
  mezcla.
- La espera a que el juego suelte una voz bloqueada tiene un tope de 0,25 ms por bloque de sonido, y una voz que sigue
  bloqueada se salta hasta que se suelte, así que una voz atascada ya no deja sin sonido la mezcla.
- Opcional, remuestreo de más calidad: `RECOMP_APU_RESAMPLER=sinc` (upstream #407). Por defecto queda como estaba.
- Opcional: un stream de música cuyo siguiente búfer llega en la "otra" ranura ya no espera para siempre
  (`RECOMP_APU_SSL_ADVANCE=1`, upstream #342).

**Controles**
- Un mando que ven a la vez XInput y SDL cuenta una sola vez, y cada mando conserva su puesto de jugador al conectar o
  quitar otro (`RECOMP_FIX_SDL_DEDUP_BACKEND`, `RECOMP_FIX_SDL_KEEP_SLOT`). La vibración se para al pausar.
- Con teclado y ratón, Alt ya no abre el menú de la ventana ni congela el juego (de upstream #405;
  `RECOMP_FIX_NO_KEYMENU=0` lo devuelve). Alt+Enter y Alt+F4 siguen funcionando.

**Instalador y configurador**
- El instalador comprueba la ISO antes de tocar la carpeta del juego, así que una ISO que no vale ya no deja una
  actualización a medias (archivos nuevos con el juego viejo). Una variable `OBIWAN_RUNTIME_DIR` olvidada ya no manda el juego a otro sitio.
- Las copias de seguridad incluyen las partidas que las instalaciones antiguas guardaban en la carpeta del juego; una
  copia solo aparece en la lista cuando está completa, y restaurar copia primero y cambia al final, así que un fallo
  deja tus partidas como estaban.
- Solo puede haber un juego abierto por carpeta de partidas. Una carpeta de partidas propia se crea si no existe.

### Pruebas

- Mantenedor: el HUD, el agua, la lluvia de Jin'ha y la introducción revisados en capturas; la reverb medida canal a
  canal y en audio grabado (ninguna muestra recortada); 23 niveles arrancados y jugados ~3 minutos cada
  uno, de forma automática. Después de los arreglos de la sección 4, Jin'ha jugado otras dos veces 4 minutos
  (sin errores en el log, capturas revisadas: niebla, lluvia, reflejo del agua y suelos sin parpadeo).
- Automáticas: las nueve baterías de pruebas del APU, con una comprobación nueva del timbre del procesador de sonido y
  otra que confirma que un flujo de sonido pasa a la siguiente lista en vez de quedarse mudo (#342); la prueba del
  renderizador sin conexión tras perder el dispositivo gráfico, con los arreglos gráficos de la sección 4
  activados y desactivados.
- **Pendiente:** las cascadas (#15) y el resto de arreglos, por quien los reportó; la reverb a oído en muchos PCs;
  francés, alemán e italiano jugando.

### Apoyo y enlaces

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (vídeo del port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): este port y mis otros mods.

Basado en el trabajo de **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp), el proyecto **xemu** (el chip de sonido
y su DSP, de Hatari/ARAnyM) y el renderer de TooTawersRecomp. Gracias también a quienes mandaron los pull requests de
xboxrecomp que esta versión adapta: #337, #342, #346, #366, #372, #379, #394, #405, #407 y #416.
