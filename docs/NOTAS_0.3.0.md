# Obi-Wan PC port 0.3.0 — notas de la versión / release notes

*Español primero · English below*

## Español

**Pre-alpha.** Necesitas tu propia ISO de *Star Wars: Obi-Wan* **(USA)**. El instalador no trae el juego: copia los
archivos de tu ISO y compila el port en tu PC.

### Novedades

- **Una sola ventana:** `Obi-Wan.exe` abre los ajustes y, al pulsar Jugar, el juego en la misma ventana; al salir del
  juego vuelves a los ajustes. Es la entrada del menú Inicio, del escritorio y del botón Jugar del instalador.
  `Jugar Obi-Wan.exe` y `Configurar Obi-Wan.exe` se siguen compilando para los accesos antiguos.
- **Imagen:** 16:9 con HUD 4:3, menús 4:3 / adaptados / estirados, vídeos originales / ampliados / estirados,
  campo de visión 60–150 %, distancia de dibujado 50–200 %, perfiles rápidos (original, rendimiento, calidad, 4K,
  máximo, 5K, 8K), MSAA/FXAA, HDR, hasta 16 sombras de personajes. Los perfiles guardados de versiones anteriores
  se siguen leyendo.
  - *Vídeos «ampliar»:* el vídeo ocupa todo el ancho y se recorta arriba y abajo un 25 % del cuadro 4:3. Las
    películas del juego ya vienen con franjas negras dentro del 4:3 (unos 1,85:1), así que lo que se recorta son esas
    franjas y no se pierde imagen. Un vídeo que ocupe todo el 4:3 sí perdería esa parte. «Estirar» no recorta pero
    deforma; «original» deja franjas a los lados.
- **FPS:** `limite_fps = 0` (sin límite) y `fps_motor` hasta 1000 (por defecto 120, el del juego).
- **Gráficos:** texturas de volumen y cubemaps (reflejos del agua), iluminación de función fija con dos caras y niebla
  generada, sesgo de profundidad de las sombras, filtrado de sombras, lectura en vivo del pushbuffer (arregla el
  pantano de Jin'ha y la corrupción en 11 de 27 niveles), agrupado de dibujos con distinto origen de vértices,
  WBINVD traducido a barrera de memoria, CopyRects sin expulsar su propio origen.
- **Audio:** el APU deja de explorar voces inactivas en cada tick (`RECOMP_APU_IDLE_SCAN`, activo): en un nivel con
  mucho audio pasó de ~32 a ~88 fps.
- **Instalador 0.3.0:** al actualizar regenera el C del juego, conserva partidas, perfiles y archivos ajenos, y
  sustituye los accesos directos antiguos por uno solo.

### Requisitos

Windows 10/11 x64, unos 4 GB libres para el juego (más el compilador de Microsoft si falta, varios GB), Internet si
hay que descargar Visual Studio 2022 Build Tools. Mando XInput (tipo Xbox) o teclado; otros mandos solo si compilas
con SDL2.

### Limitaciones conocidas

- Solo la ISO USA. Europa y España, más adelante.
- El exe no está firmado: SmartScreen avisa de «editor desconocido».
- Fallos abiertos: ver `docs/ESTADO_FALLOS_0.3.0.md` (parpadeo ocasional en Escape, cascada de Jin'ha, destello de
  la cinemática inicial, borde del agua de L03_6a, salto sobre el agua).
- En combate el límite es la CPU del propio juego recompilado, no la GPU.

### Licencias y créditos

Código del título y herramientas: GPL-3.0-only (basado en soltros/obiwan-recomp). Runtime: MIT (xboxrecomp, sp00nz y
colaboradores); archivos del APU/NV2A derivados de xemu: LGPL-2.1+ (ver `NOTICE`). El instalador lleva Python 3.12
(licencia PSF) y capstone 5.0.9 (BSD) con sus licencias. Ideas de Star Wars: Obi Comp citadas en `docs/`.
*Star Wars: Obi-Wan* es © Lucasfilm / LucasArts; proyecto de fans no oficial.

---

## English

**Pre-alpha.** You need your own *Star Wars: Obi-Wan* **(USA)** ISO. The installer contains no game data: it copies
the files from your ISO and compiles the port on your PC.

### What's new

- **One window:** `Obi-Wan.exe` opens the settings and, on Play, the game in the same window; leaving the game brings
  you back to the settings. It is the Start menu, desktop and installer Play entry. `Jugar Obi-Wan.exe` and
  `Configurar Obi-Wan.exe` are still built for old shortcuts.
- **Image:** 16:9 with a 4:3 HUD, 4:3 / adapted / stretched menus, original / zoomed / stretched movies, field of view
  60–150 %, draw distance 50–200 %, quick presets (original, performance, quality, 4K, max, 5K, 8K), MSAA/FXAA, HDR,
  up to 16 character shadows. Settings saved by earlier versions still load.
  - *Zoomed movies:* the movie fills the width and 25 % of the 4:3 frame is cut at top and bottom. The game's films
    are already letterboxed inside 4:3 (about 1.85:1), so what is cut is those black bars, not picture. A movie
    filling the whole 4:3 frame would lose that part. "Stretch" doesn't crop but distorts; "original" keeps side bars.
- **FPS:** `limite_fps = 0` (uncapped) and `fps_motor` up to 1000 (default 120, the game's own).
- **Graphics:** volume textures and cube maps (water reflections), two-sided fixed-function lighting and fog
  generation, shadow depth bias, shadow filtering, live pushbuffer reads (fixes the Jin'ha swamp and corruption in 11
  of 27 levels), batching draws with different vertex offsets, WBINVD translated to a memory fence, CopyRects no
  longer evicts its own source.
- **Audio:** the APU no longer scans idle voices every tick (`RECOMP_APU_IDLE_SCAN`, on): an audio-heavy level went
  from ~32 to ~88 fps.
- **Installer 0.3.0:** updating regenerates the game's C code, keeps saves, settings and foreign files, and replaces
  the old shortcuts with a single one.

### Requirements

Windows 10/11 x64, about 4 GB free for the game (plus Microsoft's compiler if missing, several GB), Internet if Visual
Studio 2022 Build Tools must be downloaded. XInput (Xbox-style) gamepad or keyboard; other gamepads only when built
with SDL2.

### Known limitations

- USA ISO only. Europe and Spain later.
- The exe is unsigned: SmartScreen shows "unknown publisher".
- Open bugs: see `docs/ESTADO_FALLOS_0.3.0.md` (occasional flicker in Escape, Jin'ha waterfall, intro movie flash,
  L03_6a water edge, jumping on water).
- In combat the limit is the recompiled game's own CPU code, not the GPU.

### Licenses and credits

Title code and tools: GPL-3.0-only (based on soltros/obiwan-recomp). Runtime: MIT (xboxrecomp, sp00nz and
contributors); xemu-derived APU/NV2A files: LGPL-2.1+ (see `NOTICE`). The installer ships Python 3.12 (PSF license)
and capstone 5.0.9 (BSD) with their licenses. Ideas from Star Wars: Obi Comp credited in `docs/`.
*Star Wars: Obi-Wan* is © Lucasfilm / LucasArts; unofficial fan project.

## Hashes (SHA-256)

El instalador se publica con `SHA256SUMS.txt` al lado / the installer is published with `SHA256SUMS.txt` next to it.
Los exe que compila el instalador en cada PC no son idénticos byte a byte (marca de tiempo del enlazador) / the exes
the installer builds on each PC are not byte-identical (linker timestamp).

Compilación de referencia de esta versión / reference build of this version (rama/branch `integracion/fusion-20261130`,
C regenerado desde el XBE USA, sin IPO/PGO / C regenerated from the USA XBE, no IPO/PGO):

| Archivo / File | SHA-256 |
|---|---|
| `build/obiwan-claude-completo-9/obiwan_recomp.exe` | `a179f69d7346326a05e06fd3cb994bdf1b382dafdb19e0bb2dfe2f591088780c` |
| `Obi-Wan.exe` | `d9942af56c8ae06d405515a0e8950cef5e49f20fc2322daa0796d53fc6e1fc34` |
| `Jugar Obi-Wan.exe` | `10af69cede7d3bf8edad7c117935bb9c93aad8867b51bc24959481fc83e71e0a` |
| `Configurar Obi-Wan.exe` | `58da0f05a924967f83e972336987722b8631d9b5c040a0d4813a9b655ceafdd6` |
