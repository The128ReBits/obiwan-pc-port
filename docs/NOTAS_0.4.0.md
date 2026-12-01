# Obi-Wan PC port 0.4.0 — notas de la versión / release notes

*Español primero · English below*

## Español

**Pre-alpha.** Necesitas tu propia ISO de *Star Wars: Obi-Wan* **(USA)**. El instalador no trae el juego: copia los
archivos de tu ISO y compila el port en tu PC.

### Novedades

La 0.3.0 no llegó a publicarse: esta versión incluye todo lo suyo (más abajo) y además:

- **Idiomas:** el instalador y el configurador están en español, inglés, francés, alemán e italiano. Se elige solo
  según el idioma de Windows y se puede cambiar en Configurar → Idioma. El juego sigue en el idioma de la ISO USA.
- **Jin'ha (L02_1a):** menos parpadeo y arreglado el congelado en las peleas con muchas sombras (el render
  se quedaba sin huecos para superficies y llegaba a gastar más de 70 GB de memoria).
- **Menús:** van más fluidos (copia de vértices en vez de esperar a la GPU en cada bloqueo).

- **Una sola ventana:** `Obi-Wan.exe` abre los ajustes y, al pulsar Jugar, el juego en la misma ventana; al salir del
  juego vuelves a los ajustes. Es la entrada del menú Inicio, del escritorio y del botón Jugar del instalador.
  `Jugar Obi-Wan.exe` y `Configurar Obi-Wan.exe` se siguen compilando para los accesos antiguos.
- **Imagen:** 16:9 con HUD 4:3, menús 4:3 / adaptados / estirados, vídeos originales / ajustados / estirados,
  campo de visión 60–150 %, distancia de dibujado 50–200 %, perfiles rápidos (original, rendimiento, calidad, 4K,
  máximo, 5K, 8K), MSAA/FXAA, HDR, hasta 16 sombras de personajes. Los perfiles guardados de versiones anteriores
  se siguen leyendo.
  - *Vídeos en panorámica:* «Ajustar» conserva todo el cuadro y sus subtítulos. «Estirar» llena la ventana cambiando
    las proporciones. «Original» mantiene el encuadre original.
- **FPS:** `limite_fps = 0` (sin límite) y `fps_motor` hasta 1000 (por defecto 120, el del juego).
- **Gráficos:** texturas de volumen y cubemaps (reflejos del agua), iluminación de función fija con dos caras y niebla
  generada, sesgo de profundidad de las sombras, filtrado de sombras, lectura en vivo del pushbuffer (arregla el
  pantano de Jin'ha y la corrupción en 11 de 27 niveles), agrupado de dibujos con distinto origen de vértices,
  WBINVD traducido a barrera de memoria, CopyRects sin expulsar su propio origen.
- **Audio:** el APU deja de explorar voces inactivas en cada tick (`RECOMP_APU_IDLE_SCAN`, activo): en un nivel con
  mucho audio pasó de ~32 a ~88 fps.
- **Instalador:** al actualizar regenera el C del juego, conserva partidas, perfiles y archivos ajenos, y
  sustituye los accesos directos antiguos por uno solo.

### Requisitos

Windows 10/11 x64, unos 4 GB libres para el juego (más el compilador de Microsoft si falta, varios GB), Internet si
hay que descargar Visual Studio 2022 Build Tools. Mando XInput (tipo Xbox) o teclado; otros mandos solo si compilas
con SDL2.

### Limitaciones conocidas

- Solo la ISO USA. Europa y España, más adelante.
- Al entrar en un nivel el juego se reinicia y la ventana se cierra y se abre otra (pendiente).
- El exe no está firmado: SmartScreen avisa de «editor desconocido».
- Fallos abiertos en `docs/ESTADO_FALLOS_0.3.0.md`, incluido el parpadeo en
  Escape y los defectos de agua en Jin'ha y Naboo.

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

0.3.0 was never published: this version includes all of it (below) plus:

- **Languages:** the installer and the settings tool are in Spanish, English, French, German and Italian. The
  language follows Windows and can be changed in Configure → Language. The game keeps the USA ISO's language.
- **Jin'ha (L02_1a):** less flicker, and fixed the freeze in fights with many shadows (the renderer ran out of
  surface slots and could use more than 70 GB of memory).
- **Menus:** smoother (vertices are copied instead of waiting for the GPU on every lock).

- **One window:** `Obi-Wan.exe` opens the settings and, on Play, the game in the same window; leaving the game brings
  you back to the settings. It is the Start menu, desktop and installer Play entry. `Jugar Obi-Wan.exe` and
  `Configurar Obi-Wan.exe` are still built for old shortcuts.
- **Image:** 16:9 with a 4:3 HUD, 4:3 / adapted / stretched menus, original / fitted / stretched movies, field of view
  60–150 %, draw distance 50–200 %, quick presets (original, performance, quality, 4K, max, 5K, 8K), MSAA/FXAA, HDR,
  up to 16 character shadows. Settings saved by earlier versions still load.
  - *Widescreen movies:* "Fit" preserves the full frame and subtitles. "Stretch" fills the window by changing
    the proportions. "Original" keeps the original framing.
- **FPS:** `limite_fps = 0` (uncapped) and `fps_motor` up to 1000 (default 120, the game's own).
- **Graphics:** volume textures and cube maps (water reflections), two-sided fixed-function lighting and fog
  generation, shadow depth bias, shadow filtering, live pushbuffer reads (fixes the Jin'ha swamp and corruption in 11
  of 27 levels), batching draws with different vertex offsets, WBINVD translated to a memory fence, CopyRects no
  longer evicts its own source.
- **Audio:** the APU no longer scans idle voices every tick (`RECOMP_APU_IDLE_SCAN`, on): an audio-heavy level went
  from ~32 to ~88 fps.
- **Installer:** updating regenerates the game's C code, keeps saves, settings and foreign files, and replaces
  the old shortcuts with a single one.

### Requirements

Windows 10/11 x64, about 4 GB free for the game (plus Microsoft's compiler if missing, several GB), Internet if Visual
Studio 2022 Build Tools must be downloaded. XInput (Xbox-style) gamepad or keyboard; other gamepads only when built
with SDL2.

### Known limitations

- USA ISO only. Europe and Spain later.
- Entering a level restarts the game, so the window closes and a new one opens (to do).
- The exe is unsigned: SmartScreen shows "unknown publisher".
- Open bugs are tracked in `docs/ESTADO_FALLOS_0.3.0.md`, including flicker in Escape,
  and water rendering or movement defects in Jin'ha and Naboo.

### Licenses and credits

Title code and tools: GPL-3.0-only (based on soltros/obiwan-recomp). Runtime: MIT (xboxrecomp, sp00nz and
contributors); xemu-derived APU/NV2A files: LGPL-2.1+ (see `NOTICE`). The installer ships Python 3.12 (PSF license)
and capstone 5.0.9 (BSD) with their licenses. Ideas from Star Wars: Obi Comp credited in `docs/`.
*Star Wars: Obi-Wan* is © Lucasfilm / LucasArts; unofficial fan project.

## Hashes (SHA-256)

El instalador se publica con `SHA256SUMS.txt` al lado / the installer is published with `SHA256SUMS.txt` next to it.
Los exe que compila el instalador en cada PC no son idénticos byte a byte (marca de tiempo del enlazador) / the exes
the installer builds on each PC are not byte-identical (linker timestamp).

El hash de `Instalar-Obi-Wan.exe` está en ese `SHA256SUMS.txt` (no puede ir aquí: estas notas van dentro del instalador) / the hash of `Instalar-Obi-Wan.exe` is in that `SHA256SUMS.txt` (it cannot go here: these notes ship inside the installer).
