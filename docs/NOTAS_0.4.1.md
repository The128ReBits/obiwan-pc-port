# Obi-Wan PC port 0.4.1 — notas de la versión / release notes

*Español primero · English below*

## Español

**Pre-alpha.** Necesitas tu propia ISO de *Star Wars: Obi-Wan* **(USA)**. El instalador no trae el juego: copia los
archivos de tu ISO y compila el port en tu PC. Corrige los fallos de la 0.4.0 que se reportaron (issue #2). El resto
de novedades está en [`NOTAS_0.4.0.md`](NOTAS_0.4.0.md).

### Arreglos

- **«Controller removed» con el mando conectado:** al cargar un nivel el juego se reinicia y el mando emulado de Xbox
  tiene que volver a conectarse. En algunos PC todavía no estaba listo cuando el nivel comprobaba el mando 1, y el
  juego pausaba con «Controller removed / Please reconnect controller 1» aunque no lo hubieras tocado. El mando
  emulado nunca se desconecta de verdad, así que ese aviso falso ahora se ignora. Si quieres el comportamiento
  original, `RECOMP_MANDO_QUITADO=1`.
- **DualSense y otros mandos:** el instalador no incluía SDL2, la biblioteca que maneja los mandos que no son de Xbox,
  así que el port instalado solo veía mandos XInput. Ahora va dentro: DualSense, DualShock, Switch y mandos
  genéricos.
- **Todos los niveles desbloqueados:** era un interruptor de pruebas que se quedó encendido. Está apagado. Un perfil
  guardado con la 0.4.0 conserva los niveles abiertos: si quieres jugar en orden, crea un perfil nuevo.
  (Para pruebas: `RECOMP_DESBLOQUEAR_TODO=1`.)

### Próximamente

- Voces y textos en castellano, francés, alemán e italiano (ISO PAL).
- Jugable con teclado y ratón (la mejor experiencia sigue siendo con mando: el sable va en el stick derecho).
- Una sola ventana también al cargar nivel.

### Requisitos

Windows 10/11 x64, unos 4 GB libres para el juego (más el compilador de Microsoft si falta, varios GB), Internet si
hay que descargar Visual Studio 2022 Build Tools. Mando de Xbox, DualSense, DualShock, Switch o genérico; o teclado.

### Licencias y créditos

Como en la 0.4.0 (ver `NOTICE`). Se añade SDL2 2.32.10 (licencia zlib), que el instalador compila en tu PC.
*Star Wars: Obi-Wan* es © Lucasfilm / LucasArts; proyecto de fans no oficial.

---

## English

**Pre-alpha.** You need your own *Star Wars: Obi-Wan* **(USA)** ISO. The installer contains no game data: it copies
the files from your ISO and compiles the port on your PC. This fixes the 0.4.0 bugs that were reported (issue #2).
Everything else that is new is in [`NOTAS_0.4.0.md`](NOTAS_0.4.0.md).

### Fixes

- **"Controller removed" with the controller connected:** loading a level restarts the game, and the emulated Xbox
  controller has to connect again. On some PCs it was not ready yet when the level checked controller 1, and the game
  paused with "Controller removed / Please reconnect controller 1" even though you never touched it. The emulated
  controller is never really unplugged, so that false warning is now ignored. `RECOMP_MANDO_QUITADO=1` restores the
  original behaviour.
- **DualSense and other controllers:** the installer left out SDL2, the library that handles non-Xbox controllers, so
  the installed port only saw XInput controllers. It is included now: DualSense, DualShock, Switch and generic pads.
- **All levels unlocked:** it was a test switch that was left on. It is off now. A profile saved with 0.4.0 keeps its
  levels open: if you want to play in order, start a new profile. (For testing: `RECOMP_DESBLOQUEAR_TODO=1`.)

### Coming next

- Spanish, French, German and Italian voices and text (PAL ISOs).
- Keyboard and mouse play (a controller is still the best experience: the lightsaber is on the right stick).
- A single window on level loads too.

### Requirements

Windows 10/11 x64, about 4 GB free for the game (plus Microsoft's compiler if missing, several GB), Internet if Visual
Studio 2022 Build Tools must be downloaded. Xbox, DualSense, DualShock, Switch or generic controller; or keyboard.

### Licenses and credits

As in 0.4.0 (see `NOTICE`). Adds SDL2 2.32.10 (zlib license), which the installer builds on your PC.
*Star Wars: Obi-Wan* is © Lucasfilm / LucasArts; unofficial fan project.

## Hashes (SHA-256)

El hash de `Instalar-Obi-Wan.exe` está en `SHA256SUMS.txt`, publicado al lado del instalador / the hash of
`Instalar-Obi-Wan.exe` is in `SHA256SUMS.txt`, published next to the installer.
