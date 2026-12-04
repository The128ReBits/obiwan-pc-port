# Star Wars: Obi-Wan for Windows · 0.4.5 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO.

## English

Changes accumulated since 0.4.1.

### Controllers

- The USB/XID emulation (`src/usb/ohci.c`) was adjusted so the game reads the controller's capabilities correctly
  while a level loads. The 0.4.1 filter for the false "Controller removed" message is kept.
- New optional trace: set `RECOMP_MANDO_TRACE=1` to log what the game reads from the controller. Useful for reports.

### In-game settings (F7)

- Open the menu with **F7**, **Ctrl+Shift+M** or by holding **Back+Start** for one second (**Tab+Enter** on
  keyboard). The game pauses cooperatively at the end of the frame, audio pauses too, and the cursor is released.
- The menu works with mouse, keyboard and XInput/SDL2 controllers (D-pad navigates, A selects, LB/RB change page).
  Return with F7, Ctrl+Shift+M, Esc, B/Start or the button. Settings that need a restart can be applied now or on
  next launch.
- Fixed the menu freeze from the test build, plus resizing, restoring minimised windows and **F11/Alt+Enter**.

### Keyboard and mouse

- Mouse movement controls the lightsaber by default. Mouse buttons can be bound to actions, triggers included.
- Short presses between reads are kept, held buttons stay active, wheel fractions accumulate, WASD diagonals are
  normalised. Saber movement hold: 20 ms by default, adjustable 0–200 ms (0 disables it).

### HUD

- Widescreen HUD fixed from its first draw: the tutorial icon keeps its position next to the hint, and the radio,
  dialogue panel and dialogue text share one anchor in original-proportions mode. Stretched HUD is still available.
  Widescreen formats remain experimental.

### Campaign, performance and install

- New campaigns keep the intro. If an existing save goes through the first level to build its audio cache, the port
  waits for the copy and continues to the chosen mission.
- **Performance**: **0** removes the engine's internal limit, **120** restores the original one. V-sync and the
  presentation limit are set separately. The experimental "more shadow-casting characters" option was removed.
- Faster APU path: direct access to some audio registers, plus less frequent diagnostic timing. No FPS figures are
  claimed for 0.4.5; measurements are pending.
- The installer can reuse the C translation of your ISO after verifying it, checks SDL2 is complete, and builds with
  UTF-8 paths. An install from before the verification record may need one more translation.

### Testing

- Maintainer, 4 Dec 2026: played the first level; F7 in-game; Xbox Series over Bluetooth and USB and a DualSense
  over USB, hot-plugged and unplugged several times with no failures; keyboard and mouse, including the saber
  with the mouse.
- Automated (without opening the game): isolated F7/input test OK, isolated session test OK, and a full install from
  a USA ISO OK (extract, translate, build).
- **Not tested yet:** Switch controllers, DualSense over Bluetooth, level transitions, high-DPI screens.

### Credits

Thanks to **leonkyo2-png** for reporting the controller bug on level entry and to **fransisigoswho** for the HUD
screenshot and install logs. Built on the work of **soltros** (obiwan-recomp) and **sp00nz** (xboxrecomp).

## Español

Cambios acumulados desde la 0.4.1.

### Mandos

- Se ajustó la emulación USB/XID (`src/usb/ohci.c`) para que el juego lea bien las capacidades del mando durante
  la carga de un nivel. Se mantiene el filtro de la 0.4.1 contra el falso «Controller removed».
- Nuevo trazado opcional: con `RECOMP_MANDO_TRACE=1` se registra lo que el juego lee del mando. Útil para reportes.

### Ajustes en partida (F7)

- Abre el menú con **F7**, **Ctrl+Mayús+M** o manteniendo **Back+Start** un segundo (**Tab+Intro** en teclado).
  El juego se pausa de forma cooperativa al terminar el fotograma, el audio también, y el cursor queda libre.
- El menú funciona con ratón, teclado y mandos XInput/SDL2 (cruceta navega, A selecciona, LB/RB cambian de página).
  Se vuelve con F7, Ctrl+Mayús+M, Esc, B/Start o el botón. Los ajustes que exigen reiniciar se aplican al momento
  o en el próximo arranque.
- Corregido el bloqueo del menú de la compilación de prueba, y el redimensionado, la restauración de ventanas
  minimizadas y **F11/Alt+Intro**.

### Teclado y ratón

- El movimiento del ratón maneja el sable por defecto. Se pueden asignar botones del ratón a acciones, gatillos
  incluidos.
- Se conservan las pulsaciones breves, los botones mantenidos siguen activos, la rueda acumula fracciones y las
  diagonales de WASD se normalizan. Retención del sable: 20 ms por defecto, ajustable de 0 a 200 ms (0 la desactiva).

### HUD

- HUD panorámico arreglado desde el primer dibujo: el icono del tutorial conserva su posición junto a la indicación,
  y la radio, el panel y el texto de diálogo comparten anclaje en el modo de proporción original. El HUD estirado
  sigue disponible. Los formatos panorámicos siguen siendo experimentales.

### Campaña, rendimiento e instalación

- La campaña nueva conserva la intro. Si una partida existente pasa por el primer nivel para generar su caché de
  audio, el port espera a la copia y sigue hacia la misión elegida.
- **Rendimiento**: **0** quita el límite interno del motor y **120** recupera el original. La sincronización vertical
  y el límite de presentación van aparte. Se retiró el ajuste experimental de más personajes con sombra.
- Vía rápida de APU: acceso directo a algunos registros de audio y muestreo menos frecuente del tiempo de
  diagnóstico. No se prometen cifras de FPS para la 0.4.5; faltan mediciones.
- El instalador puede reutilizar la traducción a C de tu ISO tras verificarla, comprueba que SDL2 esté completo y
  compila con rutas UTF-8. Una instalación anterior al registro de verificación puede necesitar traducirse otra vez.

### Pruebas

- Mantenedor, 4 dic 2026: primer nivel; F7 en partida; Xbox Series por Bluetooth y USB y DualSense por USB,
  conectados y desconectados en caliente varias veces sin fallos; teclado y ratón, incluido el sable con el ratón.
- Automáticas (sin abrir el juego): prueba aislada de F7 y entrada OK, prueba de sesión aislada OK e instalación
  completa desde una ISO USA OK (extracción, traducción y compilación).
- **Pendiente de probar:** mandos de Switch, DualSense por Bluetooth, transiciones de nivel y pantallas con DPI alto.

### Créditos

Gracias a **leonkyo2-png** por reportar el fallo del mando al entrar en el nivel y a **fransisigoswho** por la
captura del HUD y los registros de instalación. Basado en el trabajo de **soltros** (obiwan-recomp) y **sp00nz**
(xboxrecomp).
