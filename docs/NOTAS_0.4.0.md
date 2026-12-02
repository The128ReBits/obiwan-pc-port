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
- **Instalación mucho más rápida:** de cerca de 1 hora a unos 15 minutos en mi PC. Se reutiliza el trabajo del
  desensamblador (Capstone) en vez de repetirlo, el bloque de C traducido de 33 MB se compila por partes y los
  compiladores en paralelo se ajustan a los núcleos y la memoria de tu PC. El instalador enseña el tiempo transcurrido
  y una estimación de lo que queda en cada paso.
- **Rendimiento del render:** índices de texturas y superficies (sin recorrer toda la caché al cambiar de zona) y
  caché de shaders por usuario.
- **Tus datos:** actualizar o desinstalar no toca tus partidas ni tus perfiles de ajustes.
- **Créditos:** el configurador y el instalador muestran quién hace el port (The128ReBits) con enlaces a ModDB,
  YouTube, Ko-fi y Patreon.

### El fallo que más costó: el congelado de Jin'ha

En el pantano de Jin'ha (L02_1a), a los 30-40 segundos de pelea la imagen se quedaba verde y el juego se congelaba.
Con 16 sombras de personajes, el render se quedaba sin huecos para superficies de la GPU: echaba una para meter otra
y en el siguiente dibujo volvía a necesitar la que acababa de echar. Cada vuelta creaba texturas nuevas y Direct3D 11
no libera las viejas hasta presentar el cuadro, así que la memoria crecía sin parar: Windows llegó a registrar más
de 70 GB antes de que la GPU se rindiera. Arreglo: 64 huecos en vez de 48, nunca se echa una superficie usada en el
cuadro actual, y si se sueltan más de 512 MB se vacía la cola de la GPU para liberarlos. Antes de eso hubo que
arreglar el parpadeo del mismo nivel: el juego reescribía vértices que la GPU todavía no había dibujado, y ahora se
guarda una copia.

### Próximamente

- Voces y textos en castellano, francés, alemán e italiano (ISO PAL). Es lo siguiente.
- Textos traducidos con IA a 20-30 de los idiomas más hablados del mundo.
- Pack de texturas HD: una remasterización de *Star Wars: Obi-Wan* cuando el port esté pulido.
- Una sola ventana también al cargar nivel.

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
- **Much faster install:** from about 1 hour to about 15 minutes on my PC. The disassembler (Capstone) work is
  reused instead of repeated, the 33 MB translated C block is compiled in parts, and the parallel compilers adapt to
  your PC's cores and memory. The installer shows the elapsed time and an estimate of what is left in each step.
- **Renderer performance:** texture and surface indexes (no full cache sweep on zone changes) and a per-user shader
  cache.
- **Your data:** updating or uninstalling leaves your saves and settings profiles alone.
- **Credits:** the settings tool and the installer show who makes the port (The128ReBits) with links to ModDB,
  YouTube, Ko-fi and Patreon.

### The toughest bug: the Jin'ha freeze

In Jin'ha's swamp (L02_1a), 30-40 seconds into a fight the screen turned green and the game froze. With 16
character shadows the renderer ran out of GPU surface slots: it evicted one surface to make room for another, and the
next draw needed the one it had just evicted. Every round created new textures, and Direct3D 11 does not release the
old ones until the frame is presented, so memory kept growing: Windows logged more than 70 GB before the GPU gave up.
Fix: 64 slots instead of 48, a surface used in the current frame is never evicted, and after 512 MB of released
surfaces the GPU queue is flushed to free them. Before that, the same level's flicker had to be fixed: the game
rewrote vertices the GPU had not drawn yet, and now a copy is kept.

### Coming next

- Spanish, French, German and Italian voices and text (PAL ISOs). This is next.
- Text translated with AI into 20-30 of the most spoken languages in the world.
- HD texture pack: a remaster of *Star Wars: Obi-Wan* once the port is polished.
- A single window on level loads too.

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
