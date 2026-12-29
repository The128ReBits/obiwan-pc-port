# Star Wars: Obi-Wan — PC port (static recompilation)

*English below · Español más abajo*

A Windows port of the Original Xbox game *Star Wars: Obi-Wan* (2001) built by **static recompilation**: the game's
own code is translated to C and compiled for x86-64. Graphics are low-level: the game's Direct3D 8 library runs as
recompiled code and writes real NV2A pushbuffer commands, which a runtime thread executes on Direct3D 11. Audio runs
through the emulated MCPX APU.

**Status:** playable. Measured on one PC (Ryzen 7 5700X3D, RTX 5070 Ti) with 0.6.0, repeating the same recorded play:
281 fps on average in the swamp and 455 in the mines (0.5.5: 211 and 346). In 4K, the swamp gives about 278 with the Ultimate preset (0.5.5: 207).
Measurements and notes are in [docs/NOTAS_0.6.0.md](docs/NOTAS_0.6.0.md).

**Made by The128ReBits** · [YouTube](https://www.youtube.com/@The128ReBits) ·
[ModDB](https://www.moddb.com/members/the128rebits) · [Ko-fi](https://ko-fi.com/the128rebits) ·
[Patreon](https://www.patreon.com/The128ReBits)

🎬 **Video: 0.5.5 and 0.6.0 side by side with the same recorded play, and the original 640x480 next to 4K:**

[![Star Wars: Obi-Wan native PC port 0.6.0 - comparison video](https://img.youtube.com/vi/vzdbIxdfQ3A/maxresdefault.jpg)](https://youtu.be/vzdbIxdfQ3A)

**0.6.1** (pre-alpha): fixes for #25 (buzzing, blue squares in the pause menu, a cut-off ship sound and Mace Windu's pose),
the content LucasArts left switched off on the disc, its secret test menu, and a Secrets page in the configurator that
explains how to see it all. See [`docs/NOTAS_0.6.1.md`](docs/NOTAS_0.6.1.md).

**0.6.0** (pre-alpha): new optional lighting (light from sabers and fires, light glow, ambient occlusion and
reflections on polished floors) with an *Ultimate* preset, fewer frame-rate drops, a hang during play fixed, and an
on-screen FPS counter. See [`docs/NOTAS_0.6.0.md`](docs/NOTAS_0.6.0.md).

**0.5.5** (pre-alpha): the game's own reverb and sound effects (the Xbox sound chip's effects processor is now
emulated; it can be turned off in the settings tool), and fixes for everything reported in the Jin'ha swamp (HUD,
lines in the water, rain, waterfalls) and for the intro's edges, plus about 30 more fixes found by going through the
code (stability and loading, graphics, sound, controls, installer and save backups), several of them taken from other
people's work on xboxrecomp (credited in the notes). Thanks to leonkyo2-png. See
[`docs/NOTAS_0.5.5.md`](docs/NOTAS_0.5.5.md).

**0.5.2** (pre-alpha): fixes for everything reported on 0.5.1: the music no longer cuts out in the first fight, the
widescreen menus' side panels are a soft light instead of copies of the picture, no Windows 11 border in borderless
full screen, and a more robust installer. Thanks to leonkyo2-png. See [`docs/NOTAS_0.5.2.md`](docs/NOTAS_0.5.2.md).

**0.5.1** (pre-alpha): **about twice the FPS in combat** (same test: ~155 → ~310 fps average; in my playthroughs it no
longer drops below ~120 fps), real surround for the game, fixes for the music cutting out and the stretched widescreen
logo and menus, a Defender check on every installer, and new options in the settings tool (unlock all levels, 1440p
preset, soft shadows). Thanks again to leonkyo2-png. See [`docs/NOTAS_0.5.1.md`](docs/NOTAS_0.5.1.md).

**0.5.0** (pre-alpha): Spanish, French, German and Italian voices and text from your PAL ISO, 5.1 audio and centred
cutscene voices, fixes for the reported music, freeze and widescreen menu bugs, *Play and measure* with a shareable
report that says what limits your FPS, and less per-draw CPU work. Thanks to leonkyo2-png for most of these reports.
See [`docs/NOTAS_0.5.0.md`](docs/NOTAS_0.5.0.md).

**0.4.5** (pre-alpha): controller fix on level entry, in-game settings menu (F7) with pause, keyboard and mouse
updates and widescreen HUD fixes. See [`docs/NOTAS_0.4.5.md`](docs/NOTAS_0.4.5.md).

**0.4.1** (pre-alpha): fixes the false "Controller removed" on level loads, DualSense / DualShock / Switch
controllers now work, levels are no longer all unlocked. See [`docs/NOTAS_0.4.1.md`](docs/NOTAS_0.4.1.md).

**0.4.0**: installer and settings in 5 languages, install in about 15 minutes instead of about an
hour, 60+ FPS, Jin'ha freeze and flicker fixed. See [`docs/NOTAS_0.4.0.md`](docs/NOTAS_0.4.0.md).

**Coming next:** text in 20-30 more languages translated with AI; an HD texture pack, a full remaster of the game
once the port is polished.

**Development continues.** Please report bugs in
[Issues](https://github.com/The128ReBits/obiwan-pc-port/issues).
Anyone may use this code to improve their own Obi-Wan port (keep the licenses and credit); pull requests are welcome.

## No game data here

This repository contains **only our source code and notes**. It does **not** include the game, its XBE, any extracted
data, saves, or the generated C translation of the game (`work/obiwan-claude-completo/src/recomp/gen/`). You must own
the game and generate that code locally from your own legally obtained copy.

## Layout

| Path | What it is | License |
|---|---|---|
| `work/obiwan-claude-completo/` | Title project: launcher `main.c`, title fixes, generator tools | GPL-3.0-only (based on [soltros/obiwan-recomp](https://github.com/soltros/obiwan-recomp)) |
| `work/xboxrecomp-claude-completo9/` | Runtime: Xbox kernel, NV2A → D3D11, APU, input | MIT ([xboxrecomp](work/xboxrecomp-claude-completo9/README.md) by sp00nz); xemu-derived APU/NV2A files are LGPL-2.1+ and its DSP56300 interpreter (`src/apu/dsp`) is GPL-2.0+, see its `NOTICE` |
| `tools/` | Windows build scripts and `Obi-Wan.exe` (settings and game in one window) | GPL-3.0-only |
| `docs/` | Investigation notes (Spanish) | — |

Runtime switches are environment variables `RECOMP_FIX_<NAME>` (on by default, `=0` turns a fix off) plus opt-in
diagnostics (`RECOMP_PROF=1`, `RECOMP_EXC_DIAG=1`, ...). See `docs/CLAUDE_rendimiento_y_fallos_2026-11-25.md`.

## Play with your own ISO (installer)

You need your own *Star Wars: Obi-Wan* **(USA)** Xbox ISO to install. For Spanish, French, German or Italian voices
and text, also import that country's PAL ISO in the settings tool: **Language → Import ISO…**. The Europe ISO is
English only and is not needed.

### Easy way: `Instalar-Obi-Wan.exe`

Download **`Instalar-Obi-Wan.exe`** from [Releases](https://github.com/The128ReBits/obiwan-pc-port/releases), open it,
pick your ISO and press *Install*. It does not contain the game: it copies the game files from your ISO and compiles
the port on your PC. It brings its own small Python; if Microsoft's C++ compiler (Visual Studio 2022 Build Tools) is
missing it offers to download it from Microsoft, checks Microsoft's signature and installs it (administrator
permission once, several GB, Internet needed). Then it creates Start menu / desktop shortcuts and an entry in
*Installed apps* to uninstall it. About 4 GB free are needed for the game itself.

The installer and settings tool are available in Spanish (es), English (en), French (fr), German (de) and Italian (it).
In **Performance**, an engine FPS cap of **0** runs without the title's 120 FPS ceiling. Set it to **120** to restore
the original pacing. The presentation cap and vertical sync still follow their own settings.

**In-game settings menu:** press **F7** or **Ctrl+Shift+M**, or hold **Back+Start** (**Tab+Enter** on the keyboard)
for a second. The settings open in the same window with the game paused and the mouse released. On an XInput or
SDL2 controller, use the D-pad to navigate, A to select and LB/RB to change pages. Press F7, Ctrl+Shift+M, Esc or
B/Start, or click **Return to game (F7)**, to leave the menu. The launcher offers a restart when saved settings
differ from those used to start the game. Mouse buttons can be assigned to actions in **Controls**.

The opening crawl plays when starting a new campaign. When the game temporarily loads the first level to
build its audio cache for an existing campaign, the port waits for the copy and goes straight to the selected mission.
The widescreen HUD uses the selected proportions as soon as it draws. With original proportions, the radio icon
and dialogue panel stay aligned while the panel opens and the text appears.

- Windows SmartScreen will say *unknown publisher* because the exe is not signed: *More info → Run anyway*.
- With *Controlled folder access* on, Documents and Desktop are protected: install to the default folder.
- Uninstalling removes the port executables and shortcuts. The install folder, extracted game files, profiles,
  saves and your ISO are kept.

To build the installer yourself: `tools\build_setup_obiwan.cmd` (needs MSVC 2022 and Python 3.12 with capstone 5.0.9).

Updates can reuse code already translated from your own ISO. The installer verifies the inputs and every generated
C file and header before reusing them. An installation created before these checks needs one fresh translation.

### By hand: `Instalar Obi-Wan.cmd`

1. Install [Python](https://www.python.org/) 3.10+ and then `py -3 -m pip install capstone==5.0.9`.
2. Install [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/) with
   *Desktop development with C++*.
3. Download this repository (Code → Download ZIP), unzip it and run **`Instalar Obi-Wan.cmd`**. Pick your ISO.
   It extracts the game files to `private\game\usa`, translates the game code to C and compiles everything
   (about 4 GB of free disk space). Nothing is written to your ISO.
4. Open **`Obi-Wan.exe`**: settings and game in the same window. (`Jugar Obi-Wan.exe` and `Configurar Obi-Wan.exe`
   are still built for old shortcuts.)

Optional: put SDL2 source (tag `release-2.32.10`) in `upstream\SDL2` before step 3 for non-Xbox gamepads; without
it only XInput (Xbox-style) gamepads and the keyboard work.

## Building by hand (Windows, MSVC 2022 Build Tools)

1. `tools\build_sdl2.cmd <SDL2 source, tag release-2.32.10>` (static SDL2 for generic gamepads, optional).
2. Generate the title C into `work/obiwan-claude-completo/src/recomp/gen/` from your own `default.xbe` with
   `work/obiwan-claude-completo/tools/generate_obiwan.py` (see that folder's README).
3. `tools\build_claude_completo9.cmd` → `build\obiwan-claude-completo-9\obiwan_recomp.exe`.
4. `tools\build_obiwan_fusion.cmd` → `Obi-Wan.exe` (settings + game, one window). Optional: the separate
   `tools\build_lanzador_obiwan_completo9.cmd` and `tools\build_configurador_obiwan.cmd`.

## Credits

**Code included in this port** (each under its own licence, see the linked NOTICE files):

- **Original title project.** soltros created the GPL-3.0 title project this Windows port builds on. [obiwan-recomp](https://github.com/soltros/obiwan-recomp)
- **XBE translation and Xbox runtime.** sp00nz and the xboxrecomp contributors wrote the disassembler, C
  recompiler and runtime underlying this port, including the USB OHCI and XID implementation. This fork is pinned to
  v0.16.0 and adds the Obi-Wan level-load controller fix. [xboxrecomp](https://github.com/sp00nznet/xboxrecomp/tree/f0f8a461496a4f23d9b0aeaa284b8d70ba7ab82b) · [Contributors](work/xboxrecomp-claude-completo9/CONTRIBUTORS.md)
- **Direct3D 11 renderer.** The renderer under `gpu_tt` comes from Gumpolas and the TooTawersRecomp
  contributors, whose port uses xboxrecomp v0.12.0. The Obi-Wan fork connects it to the v0.16 command
  executor and adapts HUD placement, including the training prompt. [TooTawersRecomp, revision 81d11ad](https://github.com/Gumpolas/TooTawersRecomp/tree/81d11ad)
- **Xbox sound and graphics hardware.** The runtime includes MCPX APU and NV2A register code from xemu, with
  contributions by espes, Jannik Vogel and Matt Borgerson. The individual origins and licence terms are recorded
  in [the runtime NOTICE](work/xboxrecomp-claude-completo9/NOTICE).
- **Libraries shipped with the installer.** The SDL contributors' SDL2 handles DualSense, Switch and other
  non-XInput controllers. Capstone supplies the x86 decoder and CPython runs the installation and generation scripts.
  [SDL2](https://github.com/libsdl-org/SDL/tree/release-2.32.10) · [Capstone](https://github.com/capstone-engine/capstone) · [CPython](https://www.python.org/)

**Research references only** (read or compared; no code copied from them):

- **Camera field of view.** The widened camera idea came from goodthanksdev's independent Star Wars: Obi Comp.
  The widescreen patch for this port was written separately in `panoramica.c`. [Obi Comp camera hooks](https://github.com/onedeck-launcher/star-wars-obi-comp/blob/main/src/game/hooks.cpp)
- **Other Xbox ports.** We compared the shared Xbox runtime with sp00nz's Burnout 3 and read TGP482's
  BLACK recompile for its HUD placement. [Burnout 3](https://github.com/sp00nznet/burnout3) · [BLACK HUD](https://github.com/TGP482/BLACK-XBERecomp/blob/main/src/game/hud.cpp)
- **Hardware documentation.** xemu, Cxbx-Reloaded and XboxDevWiki for APU, NV2A and controller behaviour.
  [xemu](https://github.com/xemu-project/xemu) · [Cxbx-Reloaded](https://github.com/Cxbx-Reloaded/Cxbx-Reloaded) · [XboxDevWiki](https://xboxdevwiki.net/)

**Port, fixes and thanks:**

- The128ReBits maintains this port, launcher, settings tool and installer, developed with assistance from Claude
  and Codex. Thanks to **leonkyo2-png** for reporting the controller failure after entering the level and the
  sound mix, music, freeze and widescreen menu bugs; **Matrooper** for confirming the controller fix;
  **fransisigoswho** for the training HUD screenshot and installer logs; and **mrdeathjr28** for the Linux request.
  [Controller](https://github.com/The128ReBits/obiwan-pc-port/issues/4) · [Sound](https://github.com/The128ReBits/obiwan-pc-port/issues/6) · [Freeze](https://github.com/The128ReBits/obiwan-pc-port/issues/7) · [Music](https://github.com/The128ReBits/obiwan-pc-port/issues/8) · [Menus](https://github.com/The128ReBits/obiwan-pc-port/issues/9) · [HUD](https://github.com/The128ReBits/obiwan-pc-port/issues/3) · [Installer](https://github.com/The128ReBits/obiwan-pc-port/issues/1)

*Star Wars: Obi-Wan* is © Lucasfilm / LucasArts. This is an unofficial fan project, not affiliated with them.

---

## Español

Port a Windows de *Star Wars: Obi-Wan* (Xbox, 2001) por **recompilación estática**: el código del juego se traduce a C
y se compila para PC. Los gráficos son de bajo nivel: la biblioteca Direct3D 8 del propio juego escribe órdenes reales
de la GPU NV2A y un hilo del runtime las ejecuta sobre Direct3D 11. El sonido pasa por el APU emulado.

**Estado:** jugable. Medido en un PC (Ryzen 7 5700X3D, RTX 5070 Ti) con la 0.6.0, repitiendo la misma partida grabada:
281 fps de media en el pantano y 455 en las minas (0.5.5: 211 y 346). En 4K, el pantano da unos 278 con el perfil Ultimate (0.5.5: 207).
Las notas están en [docs/NOTAS_0.6.0.md](docs/NOTAS_0.6.0.md).

**Hecho por The128ReBits** · [YouTube](https://www.youtube.com/@The128ReBits) ·
[ModDB](https://www.moddb.com/members/the128rebits) · [Ko-fi](https://ko-fi.com/the128rebits) ·
[Patreon](https://www.patreon.com/The128ReBits)

🎬 **Vídeo: la 0.5.5 y la 0.6.0 lado a lado con la misma partida grabada, y los 640x480 originales junto al 4K:**

[![Star Wars: Obi-Wan native PC port 0.6.0 - comparison video](https://img.youtube.com/vi/vzdbIxdfQ3A/maxresdefault.jpg)](https://youtu.be/vzdbIxdfQ3A)

**0.6.1** (pre-alfa): arreglos del #25 (zumbido, cuadros azules en el menú de pausa, el sonido cortado de la nave y la
postura de Mace Windu), lo que LucasArts dejó apagado en el disco, su menú secreto de pruebas y una página de Secretos
en el configurador que explica cómo verlo todo. Ver [`docs/NOTAS_0.6.1.md`](docs/NOTAS_0.6.1.md).

**0.6.0** (pre-alfa): iluminación nueva opcional (luz de sables y fuegos, resplandor, oclusión ambiental y reflejos en
los suelos pulidos) con un perfil *Ultimate*, menos bajones de FPS, un cuelgue en partida arreglado y un contador de FPS
en pantalla. Ver [`docs/NOTAS_0.6.0.md`](docs/NOTAS_0.6.0.md).

**0.5.5** (pre-alfa): la reverb y los efectos de sonido del propio juego (ahora se emula el procesador de efectos del
chip de sonido de la Xbox; se puede apagar en el configurador), y arreglos de todo lo reportado en el pantano de Jin'ha
(HUD, líneas en el agua, lluvia, cascadas) y de los bordes de la introducción, más unos 30 arreglos encontrados
revisando el código (estabilidad y carga, gráficos, sonido, mandos, instalador y copias de partidas), varios tomados
del trabajo de otras personas en xboxrecomp (con su crédito en las notas). Gracias a leonkyo2-png. Ver
[`docs/NOTAS_0.5.5.md`](docs/NOTAS_0.5.5.md).

**0.5.2** (pre-alfa): arreglos de todo lo reportado en la 0.5.1: la música ya no se corta en la primera pelea, los
paneles laterales de los menús panorámicos son una luz suave en vez de copias de la imagen, sin borde de Windows 11 en
pantalla completa sin bordes, y un instalador más robusto. Gracias a leonkyo2-png. Ver
[`docs/NOTAS_0.5.2.md`](docs/NOTAS_0.5.2.md).

**0.5.1** (pre-alfa): **unos el doble de FPS en combate** (misma prueba: media de ~155 → ~310 fps; en mis partidas ya
no baja de unos 120 fps), sonido envolvente de verdad, arreglos de la música que se corta y del logo y los menús
estirados en panorámico, un análisis de Defender en cada instalador y opciones nuevas en el configurador (desbloquear
todos los niveles, perfil 1440p, sombras suaves). Gracias otra vez a leonkyo2-png. Ver
[`docs/NOTAS_0.5.1.md`](docs/NOTAS_0.5.1.md).

**0.5.0** (pre-alfa): voces y textos en castellano, francés, alemán e italiano desde tu ISO PAL, sonido 5.1 y voces
de cinemática centradas, arreglos de los fallos reportados de música, parón y menús panorámicos, *Jugar y medir* con
un informe para compartir que dice qué limita tus FPS, y menos trabajo de CPU por draw. Gracias a leonkyo2-png por la
mayoría de estos reportes. Ver [`docs/NOTAS_0.5.0.md`](docs/NOTAS_0.5.0.md).

**0.4.5** (pre-alfa): arreglo del mando al entrar en nivel, menú de ajustes en partida (F7) con pausa, mejoras de
teclado y ratón y arreglos del HUD panorámico. Ver [`docs/NOTAS_0.4.5.md`](docs/NOTAS_0.4.5.md).

**0.4.1** (pre-alpha): arreglado el falso «Controller removed» al cargar nivel, ya funcionan los mandos
DualSense / DualShock / Switch y los niveles ya no salen todos desbloqueados. Ver [`docs/NOTAS_0.4.1.md`](docs/NOTAS_0.4.1.md).

**0.4.0**: instalador y ajustes en 5 idiomas, instalación en unos 15 minutos en vez de cerca de
una hora, más de 60 FPS, arreglados el congelado y el parpadeo de Jin'ha. Ver [`docs/NOTAS_0.4.0.md`](docs/NOTAS_0.4.0.md).

**Próximamente:** textos en 20-30 idiomas más traducidos con IA; pack de texturas HD, una remasterización completa
del juego cuando el port esté pulido.

**El desarrollo sigue.** Los errores, en
[Issues](https://github.com/The128ReBits/obiwan-pc-port/issues). Cualquiera puede usar este código para mejorar su propio port de Obi-Wan (respetando las
licencias y citando el origen); los pull requests son bienvenidos.

Aquí **solo** hay nuestro código y nuestras notas: ni el juego, ni el XBE, ni el código traducido del juego. Cada uno
tiene que generarlo a partir de su propia copia legal.

### Jugar con tu ISO

Para instalar necesitas tu propia ISO de *Star Wars: Obi-Wan* **(USA)**. Para voces y textos en castellano, francés,
alemán o italiano, importa además la ISO PAL de ese país en el configurador: **Idioma → Importar ISO…**. La ISO Europa
está solo en inglés y no hace falta.

#### Fácil: `Instalar-Obi-Wan.exe`

Descarga **`Instalar-Obi-Wan.exe`** de [Releases](https://github.com/The128ReBits/obiwan-pc-port/releases), ábrelo,
elige tu ISO y pulsa *Instalar*. No lleva el juego dentro: copia los archivos del juego de tu ISO y compila el port en
tu PC. Trae su propio Python pequeño; si falta el compilador de C++ de Microsoft (Visual Studio 2022 Build Tools) te
ofrece descargarlo de Microsoft, comprueba la firma de Microsoft y lo instala (permiso de administrador una vez, varios
GB, hace falta Internet). Al final crea accesos directos en el menú Inicio / escritorio y una entrada en *Aplicaciones
instaladas* para desinstalarlo. Para el juego hacen falta unos 4 GB libres.
En **Rendimiento**, un límite de FPS del motor de **0** quita el tope interno de 120 FPS. Usa **120** para
recuperar el ritmo original. El límite de presentación y la sincronización vertical tienen sus propios ajustes.

**Menú de ajustes en partida.** Pulsa **F7** o **Ctrl+Mayús+M**, o mantén **Back+Start** (**Tab+Intro** en el teclado)
durante un segundo. Los ajustes se abren en la misma ventana con el juego en pausa y el ratón libre. En mandos
XInput y SDL2, la cruceta navega, A selecciona y LB/RB cambia de página. Para volver, pulsa F7, Ctrl+Mayús+M, Esc o
B/Start, o usa el botón **Volver al juego (F7)**. El lanzador ofrece reiniciar si los ajustes guardados difieren
de los usados al arrancar. En **Controles** se pueden asignar los botones del ratón a las acciones.

La intro se conserva al empezar una campaña nueva. Si el juego usa temporalmente el primer nivel para crear
la caché de audio de una campaña existente, ahora termina la copia y pasa directamente a la misión elegida.
El HUD en panorámica usa las proporciones seleccionadas desde que aparece. Con las proporciones originales,
el icono de radio y el panel de diálogo quedan alineados mientras se abre el panel y aparece el texto.

Al actualizar, el instalador puede reutilizar el código traducido desde tu ISO. Comprueba los datos de entrada y
todos los archivos C y sus cabeceras. Las instalaciones anteriores a esta comprobación se traducen una vez más.

- SmartScreen de Windows dirá *editor desconocido* porque el exe no está firmado: *Más información → Ejecutar de todas formas*.
- Con *Acceso controlado a carpetas* activado, Documentos y Escritorio están protegidos: instala en la carpeta que sale por defecto.
- Al desinstalar se retiran los ejecutables y accesos directos del port. Se conservan la carpeta de instalación,
  los archivos extraídos, los perfiles, las partidas y tu ISO.

#### A mano: `Instalar Obi-Wan.cmd`

1. Instala [Python](https://www.python.org/) 3.10 o más nuevo y luego `py -3 -m pip install capstone==5.0.9`.
2. Instala [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/) con
   *Desarrollo para el escritorio con C++*.
3. Descarga este repositorio (Code → Download ZIP), descomprímelo y abre **`Instalar Obi-Wan.cmd`**. Elige tu ISO.
   Extrae el juego en `private\game\usa`, traduce el código del juego a C y lo compila todo (hacen falta unos 4 GB
   libres). Tu ISO no se modifica.
4. Abre **`Obi-Wan.exe`**: ajustes y juego en la misma ventana. (`Jugar Obi-Wan.exe` y `Configurar Obi-Wan.exe`
   se siguen compilando para los accesos directos antiguos.)

Opcional: si pones el código de SDL2 (etiqueta `release-2.32.10`) en `upstream\SDL2` antes del paso 3, funcionan
también mandos que no son de Xbox; sin él, solo mandos XInput (tipo Xbox) y teclado.

### Créditos

**Código incluido en el port** (cada uno con su licencia, ver los avisos enlazados):

- **Base del juego y recompilación.** soltros creó el proyecto original de Obi-Wan. El desensamblador, el
  generador de C y el runtime de Xbox, incluida la base USB del mando, vienen de xboxrecomp, de sp00nz y sus
  colaboradores. [obiwan-recomp](https://github.com/soltros/obiwan-recomp) · [xboxrecomp](https://github.com/sp00nznet/xboxrecomp)
- **Gráficos.** El renderer D3D11 viene de Gumpolas y los colaboradores de TooTawersRecomp. Este port lo
  integra con xboxrecomp v0.16 y adapta el HUD. [TooTawersRecomp](https://github.com/Gumpolas/TooTawersRecomp/tree/81d11ad)
- **Sonido y registros.** Las partes del APU y los registros NV2A procedentes de xemu se detallan en el aviso
  de licencias. [Aviso del runtime](work/xboxrecomp-claude-completo9/NOTICE)
- **Bibliotecas que lleva el instalador.** SDL2 aporta el soporte para DualSense, Switch y otros mandos sin
  XInput; Capstone, el decodificador x86; CPython ejecuta la instalación. [SDL2](https://github.com/libsdl-org/SDL/tree/release-2.32.10) · [Capstone](https://github.com/capstone-engine/capstone) · [CPython](https://www.python.org/)

**Solo referencias de investigación** (leídas o comparadas; no se copió código):

- **Cámara.** La idea de ampliar el campo de visión viene del port Obi Comp de goodthanksdev; el parche
  panorámico de este port está escrito aparte en `panoramica.c`. [Obi Comp](https://github.com/onedeck-launcher/star-wars-obi-comp/blob/main/src/game/hooks.cpp)
- **Otros ports de Xbox.** Burnout 3 de sp00nz (comparado el runtime compartido) y el HUD de BLACK de TGP482. [Burnout 3](https://github.com/sp00nznet/burnout3) · [BLACK HUD](https://github.com/TGP482/BLACK-XBERecomp/blob/main/src/game/hud.cpp)
- **Documentación del hardware.** xemu, Cxbx-Reloaded y XboxDevWiki. [xemu](https://github.com/xemu-project/xemu) · [Cxbx-Reloaded](https://github.com/Cxbx-Reloaded/Cxbx-Reloaded) · [XboxDevWiki](https://xboxdevwiki.net/)

**Port, arreglos y agradecimientos:**

- The128ReBits mantiene el port, el lanzador, el configurador y el instalador, con ayuda de Claude y Codex.
  Gracias a **leonkyo2-png** por el caso del mando al entrar al nivel y los fallos de mezcla de sonido, música,
  parón y menús panorámicos; a **Matrooper** por confirmar el arreglo del mando; a **fransisigoswho** por la captura
  del HUD y los registros de instalación, y a **mrdeathjr28** por la petición de Linux. [Mando](https://github.com/The128ReBits/obiwan-pc-port/issues/4) · [Sonido](https://github.com/The128ReBits/obiwan-pc-port/issues/6) · [Parón](https://github.com/The128ReBits/obiwan-pc-port/issues/7) · [Música](https://github.com/The128ReBits/obiwan-pc-port/issues/8) · [Menús](https://github.com/The128ReBits/obiwan-pc-port/issues/9) · [HUD](https://github.com/The128ReBits/obiwan-pc-port/issues/3) · [Instalador](https://github.com/The128ReBits/obiwan-pc-port/issues/1)
