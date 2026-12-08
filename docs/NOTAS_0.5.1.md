# Star Wars: Obi-Wan for Windows · 0.5.1 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO; for Spanish,
French, German or Italian you also need that country's PAL ISO.

## English

### 1. About twice the FPS in combat

This is the big one. Combat is where the port used to struggle, because the limit was the game's own code running on
the CPU, not the graphics card. 0.5.1 makes that code itself much faster:

- **Guest registers in local variables.** The translated game code used to read and write every Xbox CPU register
  through memory. Now each translated function keeps them in local variables, so the C compiler can hold them in real
  CPU registers.
- **Full optimisation of the biggest functions.** MSVC used to give up on optimising the largest translated functions;
  it is now forced to optimise them too.
- **GPU registers in bulk** (`RECOMP_FIX_PB_BULK_REGS`): runs of GPU register writes are handled in one go instead of
  one by one.

Measured on the same PC (RTX 5070 Ti), same scripted combat test, same inputs every run:

| | 0.5.0 | 0.5.1 |
|---|---|---|
| Average | ~151–158 fps | **~306–320 fps** |
| Seconds below 120 fps | 23–26 (3–6 of them below 60) | **about 2** |

**In my own playthroughs, combat used to drop to 60 fps at times; with 0.5.1 I no longer see it go below ~120 fps.**
Your numbers will depend on your CPU, and at high internal resolution or MSAA the graphics card may become the limit;
*Play and measure* tells you which.

Note: because the game code is now optimised much harder, **the install's compile step takes longer** (roughly twice
as long; the installer's progress bar accounts for it). It's a one-time cost.

### 2. Thank you, leonkyo2-png

Once again, most of this release comes from **leonkyo2-png**'s reports: the surround sound, the music cutting out in
the training fight, the widescreen logo and menus, all with screenshots and patient retests. Every report made the
port better for everyone. **Leo, thank you!**

Thanks also to **Matrooper** (controller confirmation, #4), **fransisigoswho** (install and HUD reports, #1, #3) and
**mrdeathjr28** (Linux request, #5).

### 3. Fixed and changed

| Issue | Report | What 0.5.1 does | Status |
|---|---|---|---|
| [#10](https://github.com/The128ReBits/obiwan-pc-port/issues/10) | Windows Defender flagged the 0.5.0 installer | A false positive of Defender's machine-learning detection (`Wacatac.B!ml`) on the installer download. The 0.5.0 installer was removed the same day. The build now scans every installer with up-to-date Defender definitions, but that local scan can't see Microsoft's cloud verdict: VirusTotal showed the first 0.5.1 installer was still flagged by Microsoft (2 of 66 engines). On 8 December the installer was rebuilt (0.5.1.1) without the two patterns that look like a trojan to these detectors, and the release now has a zip alternative with no exe of ours (`Obi-Wan-PC-0.5.1-instalacion-manual.zip` + `INSTALAR-MANUAL.bat`) | Workaround: use the zip if your antivirus flags the exe |
| [#6](https://github.com/The128ReBits/obiwan-pc-port/issues/6) | No surround | 0.5.0 already sent the six Xbox channels to 5.1, but the console still told the game "stereo", so the game muted the rear part of every 3D sound. Now, when Windows opens a 5.1 output, the console reports surround to the game before its audio starts (the log says `console speaker setting: surround`). Dolby Digital/DTS are never announced, since the port has no encoder | Fixed in code with tests; **please confirm on 5.1/7.1** |
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8) | Music cuts out in the first training fight | Found the cause: when the game stops a streamed sound (the music) and starts it again, the sound chip kept the old queue of buffers. If the next chunk arrived a little late, the music played an old chunk and then skipped the start of the new one: the "cut and come back". Now stopping a stream empties its queue (`RECOMP_FIX_STREAM_OFF`) | Fixed in code with a new test; **please confirm** |
| [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | LucasArts logo and menus look stretched in widescreen | The menus were shown at 4:3, but the 3D camera behind them (the logo, the city) was still widened, so a wide view was squeezed into 4:3. Now the menus keep the original camera (`RECOMP_FIX_MENU_CAMERA`), and the logo at first start-up counts as a menu too (`RECOMP_FIX_BOOT_MENU`). Levels keep their widescreen view | Fixed in code with a new test; **please confirm** |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | ~2 minute freeze after the train | Not reproduced; 0.5.0's wait fixes stay. If it happens again, *Play and measure* and attach the report | **Not claimed as fixed** |
| [#4](https://github.com/The128ReBits/obiwan-pc-port/issues/4) | Controller | Fixed since 0.4.5 (confirmed by Matrooper) | Fixed |
| [#5](https://github.com/The128ReBits/obiwan-pc-port/issues/5) | Linux / AppImage | Not in this version | Open |

Every fix has a `RECOMP_FIX_*=0` switch that brings back the 0.5.0 behaviour, for comparison.

### 4. A more useful settings tool

- **Play → Game → Unlock all levels.** Off by default: a new game starts with the levels locked, as it should. Turn
  it on to open every level on the profile you load. The game saves it into that profile the next time it saves, and
  it can't be undone, so use a new profile if you want to keep yours.
- **1440p widescreen preset** (2560×1440, 4× MSAA, 16× anisotropic) between *High* and *4K*.
- **Shadows → Soft shadows**: blurred shadow edges (default) or the exact, harder edge of the original Xbox.
- Developer mode lists the new fix switches (bulk GPU registers, streamed sound, menu camera, start-up logo) with a
  description in every language.
- The installer and the *Credits* page now also have an **Instagram** button, next to ModDB, YouTube, Ko-fi and
  Patreon.

### Testing

- Maintainer: combat played in Spanish with the optimised game code.
- Automated, without opening the game: audio (`apu_stream`, `apu_vp`, `apu_lifecycle`, `kernel_audio_setting`),
  widescreen menus (`panoramica_menu`), the settings texts in five languages; each new test also checks that the old
  behaviour comes back with its switch at 0.
- **Not tested yet:** #6, #8 and #9 by the people who reported them; French, German and Italian in game.

### Support and links

I took a **Claude Max** subscription to speed up this port and other projects: it is what made a release like this
one possible so quickly. If you'd like to support the work:

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (video of the port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): this port and my other mods.

Built on the work of **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp) and the TooTawersRecomp renderer.

## Español

### 1. Unos el doble de FPS en combate

Es lo más importante. El combate era donde más sufría el port, porque el límite era el propio código del juego en la
CPU, no la tarjeta gráfica. La 0.5.1 hace ese código mucho más rápido:

- **Registros de la Xbox en variables locales.** El código traducido del juego leía y escribía cada registro de la CPU
  de la Xbox a través de memoria. Ahora cada función traducida los guarda en variables locales y el compilador de C
  puede tenerlos en registros reales de la CPU.
- **Optimización completa de las funciones más grandes.** MSVC dejaba sin optimizar las funciones traducidas más
  grandes; ahora se le obliga a optimizarlas también.
- **Registros de la GPU en bloque** (`RECOMP_FIX_PB_BULK_REGS`): las tandas de escrituras a registros de la GPU se
  procesan de una vez en lugar de una a una.

Medido en el mismo PC (RTX 5070 Ti), con la misma prueba de combate grabada y las mismas pulsaciones cada vez:

| | 0.5.0 | 0.5.1 |
|---|---|---|
| Media | ~151–158 fps | **~306–320 fps** |
| Segundos por debajo de 120 fps | 23–26 (3–6 de ellos por debajo de 60) | **unos 2** |

**En mis partidas, antes el combate bajaba a veces a 60 fps; con la 0.5.1 ya no lo veo bajar de unos 120 fps.** Tus
números dependen de tu CPU, y con resolución interna o MSAA altos el límite puede pasar a ser la tarjeta gráfica;
*Jugar y medir* te dice cuál.

Nota: como ahora el código del juego se optimiza mucho más, **la compilación de la instalación tarda más** (más o
menos el doble; la barra de progreso del instalador ya lo tiene en cuenta). Solo se hace una vez.

### 2. Gracias, leonkyo2-png

Otra vez, casi todo lo de esta versión sale de los reportes de **leonkyo2-png**: el sonido envolvente, la música que se
corta en el combate de entrenamiento, el logo y los menús en panorámico, todo con capturas y pruebas repetidas con
paciencia. Cada reporte ha hecho el port mejor para todos. **¡Leo, gracias!**

Gracias también a **Matrooper** (confirmó el mando, #4), **fransisigoswho** (reportes de instalación y HUD, #1, #3) y
**mrdeathjr28** (petición de Linux, #5).

### 3. Arreglado y cambiado

| Issue | Reporte | Qué hace la 0.5.1 | Estado |
|---|---|---|---|
| [#10](https://github.com/The128ReBits/obiwan-pc-port/issues/10) | Windows Defender marcó el instalador de la 0.5.0 | Un falso positivo de la detección por aprendizaje automático de Defender (`Wacatac.B!ml`) en el instalador descargado. El instalador de la 0.5.0 se quitó el mismo día. La compilación analiza cada instalador con las definiciones de Defender al día, pero ese análisis local no ve el veredicto de la nube de Microsoft: VirusTotal mostró que Microsoft seguía marcando el primer instalador de la 0.5.1 (2 de 66 motores). El 8 de diciembre se recompiló el instalador (0.5.1.1) sin los dos patrones que a estos detectores les parecen de troyano, y la release tiene ahora una alternativa en zip sin ningún exe nuestro (`Obi-Wan-PC-0.5.1-instalacion-manual.zip` + `INSTALAR-MANUAL.bat`) | Alternativa: usa el zip si tu antivirus marca el exe |
| [#6](https://github.com/The128ReBits/obiwan-pc-port/issues/6) | Sin sonido envolvente | La 0.5.0 ya mandaba los seis canales de la Xbox a 5.1, pero la consola seguía diciéndole al juego «estéreo», y el juego silenciaba la parte trasera de cada sonido 3D. Ahora, si Windows abre una salida 5.1, la consola le dice «envolvente» al juego antes de que arranque su audio (el log pone `console speaker setting: surround`). Dolby Digital/DTS no se anuncian nunca: el port no tiene codificador | Arreglado en el código con pruebas; **falta confirmarlo en 5.1/7.1** |
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8) | La música se corta en el primer combate de entrenamiento | Encontrada la causa: cuando el juego para un sonido en streaming (la música) y lo vuelve a arrancar, el chip de sonido conservaba la cola de búferes vieja. Si el siguiente trozo llegaba un poco tarde, sonaba un trozo viejo y luego se saltaba el principio del nuevo: el «se corta y vuelve». Ahora parar un stream vacía su cola (`RECOMP_FIX_STREAM_OFF`) | Arreglado en el código con una prueba nueva; **falta confirmarlo** |
| [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | Logo de LucasArts y menús estirados en panorámico | Los menús se mostraban a 4:3, pero la cámara 3D de detrás (el logo, la ciudad) seguía abierta en panorámico, así que una vista ancha quedaba apretada en 4:3. Ahora los menús usan la cámara original (`RECOMP_FIX_MENU_CAMERA`) y el logo del primer arranque cuenta también como menú (`RECOMP_FIX_BOOT_MENU`). Los niveles siguen en panorámico | Arreglado en el código con una prueba nueva; **falta confirmarlo** |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | Parón de unos 2 minutos después del tren | No reproducido; siguen los arreglos de esperas de la 0.5.0. Si vuelve a pasar, *Jugar y medir* y adjunta el informe | **No se da por arreglado** |
| [#4](https://github.com/The128ReBits/obiwan-pc-port/issues/4) | Mando | Arreglado desde la 0.4.5 (lo confirmó Matrooper) | Arreglado |
| [#5](https://github.com/The128ReBits/obiwan-pc-port/issues/5) | Linux / AppImage | No entra en esta versión | Abierto |

Cada arreglo tiene su interruptor `RECOMP_FIX_*=0` que vuelve a lo de la 0.5.0, para comparar.

### 4. Un configurador más útil

- **Jugar → Partida → Desbloquear todos los niveles.** Apagado por defecto: una partida nueva empieza con los niveles
  cerrados, como debe ser. Enciéndelo para abrir todos los niveles en el perfil que cargues. El juego lo guarda en ese
  perfil la próxima vez que guarde y no se puede deshacer: usa un perfil nuevo si quieres conservar el tuyo.
- **Perfil 1440p panorámico** (2560×1440, MSAA 4×, anisotrópico 16×) entre *Alto* y *4K*.
- **Sombras → Sombras suaves**: borde de sombra difuminado (por defecto) o el borde exacto, más duro, de la Xbox
  original.
- El modo desarrollador muestra los interruptores nuevos (registros de GPU en bloque, sonido en streaming, cámara de
  menú, logo de arranque) con su descripción en todos los idiomas.
- El instalador y la página *Créditos* tienen ahora también un botón de **Instagram**, junto a ModDB, YouTube, Ko-fi
  y Patreon.

### Pruebas

- Mantenedor: combate jugado en castellano con el código del juego optimizado.
- Automáticas, sin abrir el juego: audio (`apu_stream`, `apu_vp`, `apu_lifecycle`, `kernel_audio_setting`), menús
  panorámicos (`panoramica_menu`), los textos del configurador en cinco idiomas; cada prueba nueva comprueba también
  que con su interruptor a 0 vuelve el comportamiento anterior.
- **Pendiente:** que quien reportó #6, #8 y #9 lo confirme; francés, alemán e italiano jugando.

### Apoyo y enlaces

Me cogí una suscripción **Claude Max** para acelerar este port y otros proyectos: es lo que ha hecho posible una
versión así de rápido. Si quieres apoyar el trabajo:

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (vídeo del port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): este port y mis otros mods.

Basado en el trabajo de **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp) y el renderer de TooTawersRecomp.
