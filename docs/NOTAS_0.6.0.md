# Star Wars: Obi-Wan for Windows · 0.6.0 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game made by **The128ReBits**, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO; for Spanish,
French, German or Italian you also need that country's PAL ISO.

## English

This version is mostly about the frame rate, and it also brings new
optional lighting that the original game never had. Happy Life Day! 🎄

### 1. Thank you, leonkyo2-png

The frame-rate work in this version started with **leonkyo2-png**'s reports from the Jin'ha swamp and the Mines of
Obredaan (#17 and #18). **Leo, thank you!**

| Issue | Report | What 0.6.0 does | Status |
|---|---|---|---|
| [#17](https://github.com/The128ReBits/obiwan-pc-port/issues/17) | Severe drops in Jin'ha, near the first waterfall and at the pyramid steps | The game no longer waits for the sound thread, and sound and drawing cost less CPU (sections 2 and 3) | Should be much better; **please confirm** |
| [#18](https://github.com/The128ReBits/obiwan-pc-port/issues/18) | Extreme drops entering the mine base in Obredaan | The same work | Should be much better; **please confirm** |

I can't reproduce drops as big as Leo's on my PC, so I'm not calling these two fixed until they are confirmed.

### 2. Frame rate

Average FPS, with the slowest 1 % of frames in brackets, on the same PC (Ryzen 7 5700X3D, RTX 5070 Ti), replaying the same recorded play in both versions. The two levels where Leo had drops, with the default settings:

| Level | 0.5.5 | 0.6.0 |
|---|---|---|
| IN THE JIN'HA SWAMP | 211 (88) | **281 (120)** |
| THE MINES OF OBREDAAN | 346 (106) | **455 (159)** |

And in real 4K widescreen, with everything at max. These are approximate, from the game's own log:

| Level | 0.5.5 | 0.6.0 Ultimate, with the new lighting |
|---|---|---|
| IN THE JIN'HA SWAMP | 207 (95) | **278 (129)** |
| GROUNDED! | 113 (28) | **200 (40)** |
| STOWAWAY | **497 (168)** | 352 (145) |

STOWAWAY is slower with Ultimate because there the new lighting costs more than the rest saves: with that lighting off, 0.6.0 gives 588 (196). These are one or two runs per version (in 4K just one, except GROUNDED!, the median of three), without counting the ones disturbed by other programs or by a one-off stutter that did not come back. I have no valid 4K figure for the mines.

"In game" figures come from replaying the same recorded play with and without the change, on a Ryzen 7 5700X3D with other programs open. They are comparisons, not the FPS to expect on another computer.

- **Less waiting when voices are switched off.** The game waited for the audio thread every time it switched a sound off; that thread now wakes at once. In GROUNDED!, the average frame time went down by 31 %. In A QUEEN IN PERIL, the slowest 1 % of frames went down by 12 % and the average did not change. `RECOMP_FIX_APU_IDLE_WAKE=0` turns it off.
- **The game's decimal calculations cost less.** In game, the average frame time went down by 13 % in A QUEEN IN PERIL and 19 % in IN THE JIN’HA SWAMP; the slowest 1 % went down by more than 20 % in both.
- **The graphics card does the work of the fixed-function draws**, which the processor did before. In the offline test those draws are about 3.6 times faster. `RECOMP_FIX_RAW_FF=0` turns it off.
- **Repeated drawing orders are skipped.** In the offline test this saves 0.5 to 1 ms of processor time per frame, with the same picture. Not measured in game. `RECOMP_FIX_PB_SAME_VALUE=0` turns it off.
- **Sound has more headroom:** six buffers instead of four.

### 3. Sound without the waiting (#17 and #18)

- **Frame-rate drops in Jin’ha and the Mines of Obredaan (#17 and #18).** Regular DSP MMIO reads and writes no longer wait for the audio thread. DSP resets are still synchronized and reverb emulation remains enabled by default.
- In the synthetic Windows test, the slowest write/read pair took 7 µs with the fix and 12.6 ms with the old lock, with the DSP active throughout both runs. The effect on Leo's PC still has to be confirmed. Set `RECOMP_FIX_APU_DSP_MMIO=0` to restore the old lock for comparison.
- **The sound-effects processor uses a third less CPU.** The game's reverb runs on an emulated DSP that has about 667 µs for each chunk of audio. On a Ryzen 7 5700X3D it went from ~375 to ~241 µs per chunk (36 % less), with bit-identical output: it sounds exactly the same. On an Intel CPU with efficiency cores it could run over that time, the most likely cause of the drops in #17 and #18.
- **The audio thread asks Windows for audio priority** (MMCSS "Pro Audio") and opts out of power throttling, so it does not end up on an efficiency core. `RECOMP_FIX_APU_THREAD_PRIO=0` leaves it as it was.
- **Fixed a rare DSP fault:** if the game changed an instruction of the effects program just as the DSP ran it, the DSP could keep running the old instruction until the next write. It now always runs the one in memory.

### 4. New lighting, and the Ultimate preset

- **New, optional lighting.** Four effects the original game does not have. They are off by default: with all of them set to "No", the picture is the usual one.
  - **Light from sabers and fires:** sabers, fires, explosions and powers light the ground, walls and characters near them in their own colour.
  - **Light glow:** very bright areas give off a halo.
  - **Ambient occlusion:** corners and the ground under characters and objects get darker. It uses GTAO, the same technique as our King Kong port.
  - **Floor reflections:** polished floors reflect characters, objects and walls. It only acts in the levels that have that kind of floor (THE SHADOWS OF CORUSCANT, THE INFORMANT, SECRET OF THE BLACK HETH, ESCAPE!, BETRAYAL, STOWAWAY, GROUNDED! and VALUABLE ASSISTANCE); levels with earth, grass or sand do not change.
  - The HUD, the texts and the sky do not change.
  - The graphics card does this work. On a modest card, use "soft" or turn off the ones you do not want.
- **"Ultimate (4K + new lighting)" preset** in the configurator, Graphics page: widescreen 4K, 4× MSAA with FXAA, 16× filtering and the four effects on. The "New lighting" section sets each one separately (no, soft, medium or strong).
- **Real 4K when Windows scaling is above 100 %.** The game did not tell Windows that it handles the scale itself, so on a 4K screen set to 200 % the picture left the game at 1080p and Windows stretched it. Full screen now uses every pixel of the monitor. `RECOMP_FIX_DPI=0` restores the old behaviour.
- **On-screen FPS counter**, optional and off by default (configurator, Display page).

### 5. Fixed hangs

- **The game could hang during play** because a notice from the sound chip was lost. Seen in GROUNDED!. In the stress test, the old code loses thousands of notices out of 400,000 and the new one loses none. The mission was replayed more than ten times without a hang. `RECOMP_FIX_APU_IRQ_LINE=0` restores the old behaviour.
- **Fixed a start with no picture:** the game could search forever for a script variable.

### 6. Testing

- My recorded playthrough of the whole game is now replayed mission by mission, so every comparison goes through the
  same scenes with the same buttons.
- The game and the runtime's automatic tests pass.
- There are still drops in GROUNDED!, A QUEEN IN PERIL, DARTH MAUL and RESCUE ON TATOOINE.
- **Not tested yet:** the drops of #17 and #18 on Leo's PC; the new lighting on modest graphics cards and with HDR;
  French, German and Italian in game.

### Support and links

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (video of the port: https://youtu.be/vzdbIxdfQ3A) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): this port and my other mods.

Built on the work of **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp), the **xemu** project (sound chip and its
DSP, from Hatari/ARAnyM) and the TooTawersRecomp renderer.

## Español

Esta versión va sobre todo de FPS, y además trae una iluminación nueva,
opcional, que el juego original nunca tuvo. ¡Feliz Día de la Vida! 🎄

### 1. Gracias, leonkyo2-png

El trabajo de FPS de esta versión empezó con los reportes de **leonkyo2-png** en el pantano de Jin'ha y las Minas de
Obredaan (#17 y #18). **¡Leo, gracias!**

| Issue | Reporte | Qué hace la 0.6.0 | Estado |
|---|---|---|---|
| [#17](https://github.com/The128ReBits/obiwan-pc-port/issues/17) | Bajones fuertes en Jin'ha, cerca de la primera cascada y en los escalones de la pirámide | El juego ya no espera al hilo de sonido, y el sonido y el dibujo gastan menos CPU (apartados 2 y 3) | Debería ir mucho mejor; **falta confirmarlo** |
| [#18](https://github.com/The128ReBits/obiwan-pc-port/issues/18) | Bajones extremos al entrar en la base de las minas de Obredaan | El mismo trabajo | Debería ir mucho mejor; **falta confirmarlo** |

En mi PC no consigo bajones tan grandes como los de Leo, así que no los doy por arreglados hasta que se confirme.

### 2. FPS

FPS de media y, entre paréntesis, el 1 % de fotogramas más lentos, en el mismo PC (Ryzen 7 5700X3D, RTX 5070 Ti) y repitiendo la misma partida grabada en las dos versiones. Los dos niveles donde Leo tenía bajones, con los ajustes de siempre:

| Nivel | 0.5.5 | 0.6.0 |
|---|---|---|
| IN THE JIN'HA SWAMP | 211 (88) | **281 (120)** |
| THE MINES OF OBREDAAN | 346 (106) | **455 (159)** |

Y en 4K real panorámico, con todo al máximo. Son aproximados, sacados del registro del propio juego:

| Nivel | 0.5.5 | 0.6.0 Ultimate, con la luz nueva |
|---|---|---|
| IN THE JIN'HA SWAMP | 207 (95) | **278 (129)** |
| GROUNDED! | 113 (28) | **200 (40)** |
| STOWAWAY | **497 (168)** | 352 (145) |

STOWAWAY va más lento con Ultimate porque ahí la luz nueva cuesta más de lo que ahorra el resto: con esa luz apagada, la 0.6.0 da 588 (196). Son una o dos pasadas por versión (en 4K solo una, salvo GROUNDED!, que es la mediana de tres), sin contar las que estropeó otro programa o un tirón suelto que no volvió a salir. De las minas no tengo una cifra válida en 4K.

Las cifras «en partida» salen de repetir la misma partida grabada con el cambio y sin él, en un Ryzen 7 5700X3D con otros programas abiertos. Sirven para comparar, no como FPS esperables en otro equipo.

- **Menos esperas al apagar voces.** El juego esperaba al hilo de audio cada vez que apagaba un sonido; ahora ese hilo despierta al momento. En GROUNDED!, el tiempo medio por fotograma bajó un 31 %. En A QUEEN IN PERIL, el 1 % de fotogramas más lentos bajó un 12 % y la media no cambió. `RECOMP_FIX_APU_IDLE_WAKE=0` lo quita.
- **Los cálculos con decimales del juego cuestan menos.** En partida, el tiempo medio por fotograma bajó un 13 % en A QUEEN IN PERIL y un 19 % en IN THE JIN’HA SWAMP; el 1 % más lento bajó más de un 20 % en las dos.
- **La tarjeta gráfica hace el trabajo de los dibujos de función fija**, que antes hacía el procesador. En la prueba sin partida, esos dibujos van unas 3,6 veces más rápido. `RECOMP_FIX_RAW_FF=0` lo quita.
- **Se saltan las órdenes de dibujo repetidas.** En la prueba sin partida ahorra entre 0,5 y 1 ms de procesador por fotograma, con la misma imagen. No se ha medido en partida. `RECOMP_FIX_PB_SAME_VALUE=0` lo quita.
- **El sonido tiene más margen:** seis búferes en lugar de cuatro.

### 3. Sonido sin esperas (#17 y #18)

- **Bajones de FPS en Jin’ha y las Minas de Obredaan (#17 y #18).** Las lecturas y escrituras normales en la ventana MMIO del DSP ya no esperan al hilo de audio. Los reinicios del DSP siguen sincronizados y la emulación de la reverberación sigue activa por defecto.
- En la prueba sintética de Windows, la pareja escritura/lectura más lenta tardó 7 µs con el arreglo y 12,6 ms con el bloqueo anterior, con el DSP activo durante ambas mediciones. Queda por confirmar el efecto en el PC de Leo. Para repetir la comparación, `RECOMP_FIX_APU_DSP_MMIO=0` restaura el bloqueo anterior.
- **El procesador de efectos de sonido gasta un tercio menos de CPU.** La reverberación del juego corre en un DSP emulado que tiene unos 667 µs por cada trozo de audio. En un Ryzen 7 5700X3D bajó de ~375 a ~241 µs por trozo (un 36 % menos), con un resultado idéntico bit a bit: suena exactamente igual. En un procesador Intel con núcleos de eficiencia era fácil pasarse de ese tiempo, que es la causa más probable de los bajones de #17 y #18.
- **El hilo de audio pide prioridad de audio a Windows** (MMCSS "Pro Audio") y que no lo frenen para ahorrar energía, para que no acabe en un núcleo de eficiencia. `RECOMP_FIX_APU_THREAD_PRIO=0` lo deja como estaba.
- **Arreglado un fallo raro del DSP:** si el juego cambiaba una instrucción del programa de efectos justo mientras el DSP la ejecutaba, el DSP podía seguir ejecutando la instrucción vieja hasta la siguiente escritura. Ahora siempre ejecuta la que hay en memoria.

### 4. Iluminación nueva y perfil Ultimate

- **Iluminación nueva, opcional.** Cuatro efectos que el juego original no tiene. Vienen apagados: con ellos en «No», la imagen es la de siempre.
  - **Luz de sables y fuegos:** los sables, los fuegos, las explosiones y los poderes iluminan de su color el suelo, las paredes y los personajes cercanos.
  - **Resplandor de las luces:** las zonas muy brillantes desprenden un halo.
  - **Oclusión ambiental:** se oscurecen los rincones y el suelo bajo los personajes y los objetos. Usa GTAO, la misma técnica que nuestro port de King Kong.
  - **Reflejos en el suelo:** los suelos pulidos reflejan los personajes, los objetos y las paredes. Solo actúa en los niveles que tienen ese tipo de suelo (THE SHADOWS OF CORUSCANT, THE INFORMANT, SECRET OF THE BLACK HETH, ESCAPE!, BETRAYAL, STOWAWAY, GROUNDED! y VALUABLE ASSISTANCE); en los de tierra, hierba o arena no cambia nada.
  - El marcador, los textos y el cielo no cambian.
  - Los efectos los hace la tarjeta gráfica. Con una tarjeta modesta, usa «suave» o apaga los que no quieras.
- **Perfil «Ultimate (4K + luz nueva)»** en el configurador, página Gráficos: 4K panorámico, MSAA 4× con FXAA, filtrado 16× y los cuatro efectos encendidos. La sección «Iluminación nueva» permite elegir cada uno por separado (no, suave, media o fuerte).
- **4K de verdad con la escala de Windows por encima del 100 %.** El juego no avisaba a Windows de que él mismo se encarga de la escala; en una pantalla 4K puesta al 200 %, la imagen salía a 1080p y Windows la estiraba. A pantalla completa ahora usa todos los píxeles del monitor. `RECOMP_FIX_DPI=0` deja el comportamiento anterior.
- **Contador de FPS en pantalla**, opcional y apagado por defecto (configurador, página Pantalla).

### 5. Cuelgues arreglados

- **El juego podía quedarse colgado en una partida** porque se perdía un aviso del chip de sonido. Se vio en GROUNDED!. En la prueba forzada, el código anterior pierde miles de avisos de 400.000 y el nuevo, ninguno. La misión se repitió más de diez veces sin colgarse. `RECOMP_FIX_APU_IRQ_LINE=0` deja el comportamiento anterior.
- **Arreglado un arranque sin imagen:** el juego podía quedarse buscando para siempre una variable de un guion.

### 6. Pruebas

- Mi partida grabada de todo el juego se repite ahora misión a misión, así cada comparación pasa por las mismas
  escenas con los mismos botones.
- Pasan las pruebas automáticas del juego y del motor.
- Sigue habiendo bajones en GROUNDED!, A QUEEN IN PERIL, DARTH MAUL y RESCUE ON TATOOINE.
- **Sin probar todavía:** los bajones de #17 y #18 en el PC de Leo; la iluminación nueva en tarjetas modestas y con
  HDR; francés, alemán e italiano en partida.

### Apoyo y enlaces

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (vídeo del port: https://youtu.be/vzdbIxdfQ3A) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): este port y mis otros mods.

Hecho sobre el trabajo de **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp), el proyecto **xemu** (chip de sonido
y su DSP, de Hatari/ARAnyM) y el renderizador de TooTawersRecomp.
