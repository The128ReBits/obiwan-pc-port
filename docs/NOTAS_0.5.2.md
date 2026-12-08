# Star Wars: Obi-Wan for Windows · 0.5.2 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO; for Spanish,
French, German or Italian you also need that country's PAL ISO.

## English

A fix release for everything reported on 0.5.1. Same speed as 0.5.1 (about twice 0.5.0's FPS in combat).

### 1. Thank you, leonkyo2-png

Every fix in this version comes from **leonkyo2-png**'s report ([#11](https://github.com/The128ReBits/obiwan-pc-port/issues/11))
and retests of #6, #8 and #9, with captures that pointed straight at each problem. **Leo, thank you!**

### 2. Fixed

| Issue | Report | What 0.5.2 does | Status |
|---|---|---|---|
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8) | The music still cut out in 0.5.1 | The real cause, found in the first fight of a new game: the game's sound library first used some memory pages for one buffer, then built the music's stream on the same pages in another place, and the port kept reading the old copy (silence). Every 1.9 s of music played ~1.1 s of silence. Now, when the game's own sound code points those pages at the new place, the sound chip reads the new place (`RECOMP_FIX_DSOUND_WINDOW_NAME`). Measured in that fight: no silent seconds left | Fixed, with a new test; **please confirm** |
| [#11](https://github.com/The128ReBits/obiwan-pc-port/issues/11), [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | In widescreen, the side panels of the menus showed copies of the picture (the LucasArts logo and the menu frames, mirrored and in steps) | The side panels are now a soft light taken from the edge of the picture, blurred and fading to the screen edge, with no seam where they meet it. The opening crawl keeps its starfield | Fixed; **please confirm** |
| [#11](https://github.com/The128ReBits/obiwan-pc-port/issues/11) | A thin line around the screen in borderless full screen | It was the Windows 11 border of the settings tool's window (exactly its colour), which Windows kept drawing when that window became the full-screen game. The window now drops the rounded corners and the border while it fills the monitor, and gets them back in a window | Fixed; **please confirm** |
| [#6](https://github.com/The128ReBits/obiwan-pc-port/issues/6) | No surround | Confirmed working by Leo in 0.5.1 | Fixed |
| [#10](https://github.com/The128ReBits/obiwan-pc-port/issues/10) | Antivirus flags the installer | A false positive. If your antivirus flags `Instalar-Obi-Wan.exe`, use the zip (`Obi-Wan-PC-0.5.2-instalacion-manual.zip` + `INSTALAR-MANUAL.bat`), which has no exe of ours | Workaround: the zip |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | ~2 minute freeze after the train | Not reproduced. If it happens again, *Play and measure* and attach the report | **Not claimed as fixed** |

Every fix has a `RECOMP_FIX_*=0` switch that brings back the old behaviour, for comparison.

### 3. Installer

- Installing a new version over an old one now rebuilds the game from scratch when the sources changed, instead of
  possibly reusing old compiled files.
- `INSTALAR-MANUAL.bat` accepts the ISO path relative to where you run it.
- If the install log can't be written, the install continues and shows its output in the console.
- An install folder with a single `%` in its name is accepted; more than one is refused with a clear message.

### Testing

- Maintainer: the music measured in the first fight of a new game; the menus checked in captures; the border
  measured with a test program doing the same Windows calls on a 4K Windows 11 screen.
- Automated: `apu_phys` (the #8 fix, and that its switch at 0 brings the bug back), plus the existing audio and
  widescreen tests.
- **Not tested yet:** #8, #9 and #11 by the person who reported them; French, German and Italian in game.

### Support and links

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (video of the port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): this port and my other mods.

Built on the work of **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp) and the TooTawersRecomp renderer.

## Español

Una versión de arreglos para todo lo reportado en la 0.5.1. Misma velocidad que la 0.5.1 (unos el doble de FPS en
combate que la 0.5.0).

### 1. Gracias, leonkyo2-png

Todos los arreglos de esta versión salen del reporte de **leonkyo2-png** ([#11](https://github.com/The128ReBits/obiwan-pc-port/issues/11))
y de sus pruebas de #6, #8 y #9, con capturas que señalaban directamente cada problema. **¡Leo, gracias!**

### 2. Arreglado

| Issue | Reporte | Qué hace la 0.5.2 | Estado |
|---|---|---|---|
| [#8](https://github.com/The128ReBits/obiwan-pc-port/issues/8) | La música se seguía cortando en la 0.5.1 | La causa de verdad, encontrada en la primera pelea de una partida nueva: la biblioteca de sonido del juego usaba primero unas páginas de memoria para un búfer y luego montaba el stream de la música en esas mismas páginas en otro sitio, y el port seguía leyendo la copia vieja (silencio). De cada 1,9 s de música sonaban ~1,1 s de silencio. Ahora, cuando el propio código de sonido del juego apunta esas páginas al sitio nuevo, el chip de sonido lee el sitio nuevo (`RECOMP_FIX_DSOUND_WINDOW_NAME`). Medido en esa pelea: ya no queda ningún segundo en silencio | Arreglado, con una prueba nueva; **falta confirmarlo** |
| [#11](https://github.com/The128ReBits/obiwan-pc-port/issues/11), [#9](https://github.com/The128ReBits/obiwan-pc-port/issues/9) | En panorámico, los paneles laterales de los menús mostraban copias de la imagen (el logo de LucasArts y los marcos del menú, en espejo y escalonados) | Los paneles laterales son ahora una luz suave sacada del borde de la imagen, difuminada y apagándose hacia el borde de la pantalla, sin costura donde se juntan con ella. La introducción con el texto que sube conserva su campo de estrellas | Arreglado; **falta confirmarlo** |
| [#11](https://github.com/The128ReBits/obiwan-pc-port/issues/11) | Una línea fina alrededor de la pantalla en pantalla completa sin bordes | Era el borde de Windows 11 de la ventana del configurador (exactamente de su color), que Windows seguía dibujando cuando esa ventana pasaba a ser el juego a pantalla completa. Ahora la ventana quita las esquinas redondeadas y el borde mientras ocupa el monitor, y los recupera en ventana | Arreglado; **falta confirmarlo** |
| [#6](https://github.com/The128ReBits/obiwan-pc-port/issues/6) | Sin sonido envolvente | Leo confirmó que funciona en la 0.5.1 | Arreglado |
| [#10](https://github.com/The128ReBits/obiwan-pc-port/issues/10) | El antivirus marca el instalador | Un falso positivo. Si tu antivirus marca `Instalar-Obi-Wan.exe`, usa el zip (`Obi-Wan-PC-0.5.2-instalacion-manual.zip` + `INSTALAR-MANUAL.bat`), que no lleva ningún exe nuestro | Alternativa: el zip |
| [#7](https://github.com/The128ReBits/obiwan-pc-port/issues/7) | Parón de unos 2 minutos después del tren | No reproducido. Si vuelve a pasar, *Jugar y medir* y adjunta el informe | **No se da por arreglado** |

Cada arreglo tiene su interruptor `RECOMP_FIX_*=0` que vuelve al comportamiento anterior, para comparar.

### 3. Instalador

- Instalar una versión nueva encima de una vieja ahora recompila el juego desde cero si cambiaron las fuentes, en vez
  de poder reutilizar archivos compilados viejos.
- `INSTALAR-MANUAL.bat` acepta la ruta de la ISO relativa a donde lo ejecutas.
- Si no se puede escribir el log de instalación, la instalación sigue y muestra su salida en la consola.
- Se acepta una carpeta de instalación con un solo `%` en el nombre; con más de uno se rechaza con un mensaje claro.

### Pruebas

- Mantenedor: la música medida en la primera pelea de una partida nueva; los menús revisados en capturas; el borde
  medido con un programa de prueba que hace las mismas llamadas a Windows, en una pantalla 4K con Windows 11.
- Automáticas: `apu_phys` (el arreglo de #8, y que con su interruptor a 0 vuelve el fallo), además de las pruebas de
  audio y panorámico que ya había.
- **Pendiente:** que quien reportó #8, #9 y #11 lo confirme; francés, alemán e italiano jugando.

### Apoyo y enlaces

- [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)
- [YouTube](https://www.youtube.com/@The128ReBits) (vídeo del port: https://youtu.be/vvkBOKREKyI) ·
  [Instagram](https://www.instagram.com/the128rebits)
- [ModDB](https://www.moddb.com/members/the128rebits): este port y mis otros mods.

Basado en el trabajo de **soltros** (obiwan-recomp), **sp00nz** (xboxrecomp) y el renderer de TooTawersRecomp.
