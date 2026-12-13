# Star Wars: Obi-Wan for Windows · 0.5.3 (pre-alpha)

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

| Issue | Report | What 0.5.3 does | Status |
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
played the mix dry. 0.5.3 emulates it, using the DSP56300 core from [xemu](https://github.com/xemu-project/xemu) plus
the instructions this game needs that xemu's core did not have.

- Measured in game: the speakers keep the level of the dry mix, the reverb is added on top, and no sample clips.
- Cost: on the test PC, with nothing else running, 0.41–0.60 ms of CPU for each 0.67 ms of audio (60–90% of one core).
  The game checks every 10 seconds: if the sound work (voices plus effects) averages over 0.60 ms per block twice in a
  row, it turns the effects off by itself and keeps playing the dry mix. Until then a busy PC can stutter for those
  20 seconds. With the CPU at 90% on other programs the test PC got there, and the effects went off.
- New option in the settings tool: **Audio → Sound effects (reverb)**. *No* gives you the 0.5.2 sound
  (`RECOMP_FIX_APU_DSP=0`).
- The sound chip's last stage (the encoder used for Dolby Digital output) stays off: the PC plays the mix directly.

### Testing

- Maintainer: Jin'ha's HUD, water, rain and the intro checked in captures; the reverb measured channel by channel
  and in recorded audio (no clipped samples); 23 levels started and played ~3 minutes each, automated.
- Automated: the nine APU test suites, including a new check of the sound processor's doorbell handling.
- **Not tested yet:** the waterfalls (#15) and the other fixes by the person who reported them; the reverb by ear on
  many PCs; French, German and Italian in game.

### Support and links

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (video of the port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): this port and my other mods.

Built on the work of **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp), the **xemu** project (sound chip and its
DSP, from Hatari/ARAnyM) and the TooTawersRecomp renderer.

## Español

Arreglos para todo lo reportado en el pantano de Jin'ha, los bordes de la introducción, y la reverb y los efectos de
sonido del propio juego, que el port no reproducía hasta ahora.

### 1. Gracias, leonkyo2-png

Todos los arreglos gráficos de esta versión salen de los reportes de **leonkyo2-png** desde el pantano de Jin'ha
(#13 a #16) y la introducción (#9), con capturas que mostraban exactamente dónde mirar. **¡Leo, gracias!**

### 2. Arreglado

| Issue | Reporte | Qué hace la 0.5.3 | Estado |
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
saltaba ese procesador y sonaba la mezcla en seco. La 0.5.3 lo emula, con el núcleo DSP56300 de
[xemu](https://github.com/xemu-project/xemu) más las instrucciones que usa este juego y que a ese núcleo le faltaban.

- Medido jugando: los altavoces mantienen el nivel de la mezcla en seco, la reverb se suma encima y no se recorta
  ninguna muestra.
- Coste: en el PC de pruebas, sin nada más abierto, 0,41–0,60 ms de CPU por cada 0,67 ms de audio (60–90 % de un
  núcleo). El juego lo mide cada 10 segundos: si el sonido (voces y efectos) pasa de 0,60 ms por bloque de media dos
  veces seguidas, quita los efectos solo y sigue con la mezcla en seco. Hasta entonces, en un PC ocupado puede haber
  cortes durante esos 20 segundos. Con la CPU al 90 % por otros programas, el PC de pruebas llegó a ese punto y los
  efectos se apagaron.
- Opción nueva en el configurador: **Audio → Efectos de sonido (reverb)**. *No* deja el sonido de la 0.5.2
  (`RECOMP_FIX_APU_DSP=0`).
- La última etapa del chip (el codificador para salida Dolby Digital) sigue apagada: el PC reproduce la mezcla
  directamente.

### Pruebas

- Mantenedor: el HUD, el agua, la lluvia de Jin'ha y la introducción revisados en capturas; la reverb medida canal a
  canal y en audio grabado (ninguna muestra recortada); 23 niveles arrancados y jugados ~3 minutos cada
  uno, de forma automática.
- Automáticas: las nueve baterías de pruebas del APU, con una comprobación nueva del timbre del procesador de sonido.
- **Pendiente:** las cascadas (#15) y el resto de arreglos, por quien los reportó; la reverb a oído en muchos PCs;
  francés, alemán e italiano jugando.

### Apoyo y enlaces

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (vídeo del port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): este port y mis otros mods.

Basado en el trabajo de **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp), el proyecto **xemu** (el chip de sonido
y su DSP, de Hatari/ARAnyM) y el renderer de TooTawersRecomp.
