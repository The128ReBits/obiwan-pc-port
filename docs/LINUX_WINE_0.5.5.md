# Obi-Wan 0.5.5 bajo Wine/Proton (Linux) · prueba del 16-12-2026

[Español](#español) · [English](#english) · Issue [#5](https://github.com/The128ReBits/obiwan-pc-port/issues/5)

## Español

Prueba hecha en Linux (Ubuntu 24.04, Wine 9.0 de Ubuntu) **sin ISO y sin GPU**: no se pudo arrancar el juego,
solo todo lo que funciona sin él.

| Qué | Resultado |
|---|---|
| `Instalar-Obi-Wan.exe` (SHA-256 `16231bed…`) | Abre y dibuja bien la ventana ([captura](wine/instalador_wine_0.5.5.png)) |
| Python 3.12 + capstone del ZIP manual | Funcionan (`python\python.exe`, capstone 5.0.7) |
| `tools/instalar_obiwan.py` | Arranca; con una ISO falsa da el error correcto ("not an Xbox game image") |
| Reserva de memoria nueva de la 0.5.5 (`RECOMP_WIN_PLACEHOLDER`, upstream #416) | Wine tiene `VirtualAlloc2` y `MapViewOfFile3`; las 34 ventanas de memoria del juego (RAM, 28 espejos, ventana contigua, apertura tiled, NV2A, MCPX, flash) se mapean sin error 487 y los alias funcionan. Probado con [`tools/wine/prueba_memoria_wine.c`](../tools/wine/prueba_memoria_wine.c), una copia de esa lógica (no el archivo real) |
| Compilar el port | **Bloqueado**: sin Visual Studio 2022 Build Tools el instalador para ("Visual Studio 2022 … was not found"). El instalador de Microsoft (`vs_BuildTools.exe`) no es fiable bajo Wine; no se probó (licencia de Microsoft y varios GB) |

**Sin probar:** el juego en sí (gráficos con DXVK o con el Direct3D de Wine, mandos, sonido WASAPI), Proton y
Steam Deck. Hace falta alguien en Linux con la ISO.

**Siguiente paso propuesto:** el bloqueo real es el compilador. Opciones, de más fácil a más trabajo:
1. Que alguien compile en Windows y pruebe solo el juego ya compilado en Linux con su propia ISO.
2. Documentar cómo compilar en Linux con [msvc-wine](https://github.com/mstorsjo/msvc-wine) (MSVC corriendo en Wine).
3. Compilar en Linux con clang-cl + lld-link y el SDK de Windows (por ejemplo con xwin), sin Wine para compilar.

**Notas para quien repita la prueba:**
- `wine prueba_memoria_wine.exe` debe terminar con código 0 y "34 ok, 0 failed | aliasing checks: 2/2".
- En el contenedor de la prueba Wine se caía al arrancar como root ("double free or corruption"); como usuario
  normal funcionó. Esto es del contenedor, no del port.
- `RECOMP_WIN_PLACEHOLDER=0` apaga la reserva nueva para comparar.

## English

Tested on Linux (Ubuntu 24.04, Ubuntu's Wine 9.0) **with no ISO and no GPU**: the game itself could not be started,
only everything that works without it.

| What | Result |
|---|---|
| `Instalar-Obi-Wan.exe` (SHA-256 `16231bed…`) | Opens and draws its window correctly ([screenshot](wine/instalador_wine_0.5.5.png)) |
| Python 3.12 + capstone from the manual zip | Work (`python\python.exe`, capstone 5.0.7) |
| `tools/instalar_obiwan.py` | Starts; with a fake ISO it gives the right error ("not an Xbox game image") |
| 0.5.5's new memory reservation (`RECOMP_WIN_PLACEHOLDER`, upstream #416) | Wine has `VirtualAlloc2` and `MapViewOfFile3`; all 34 of the game's memory windows (RAM, 28 mirrors, contiguous window, tiled aperture, NV2A, MCPX, flash) map with no error 487 and aliasing works. Tested with [`tools/wine/prueba_memoria_wine.c`](../tools/wine/prueba_memoria_wine.c), a copy of that logic (not the real file) |
| Building the port | **Blocked**: without Visual Studio 2022 Build Tools the installer stops ("Visual Studio 2022 … was not found"). Microsoft's installer (`vs_BuildTools.exe`) is unreliable under Wine; not tried (Microsoft's license and several GB) |

**Not tested:** the game itself (graphics through DXVK or Wine's Direct3D, controllers, WASAPI sound), Proton and
Steam Deck. That needs someone on Linux with the ISO.

**Proposed next step:** the real blocker is the compiler. Options, easiest first:
1. Someone builds on Windows and only the built game is tested on Linux with that person's own ISO.
2. Document building on Linux with [msvc-wine](https://github.com/mstorsjo/msvc-wine) (MSVC running in Wine).
3. Build on Linux with clang-cl + lld-link and the Windows SDK (for example via xwin), with no Wine for the build.

**Notes for anyone repeating the test:**
- `wine prueba_memoria_wine.exe` should exit with code 0 and "34 ok, 0 failed | aliasing checks: 2/2".
- In the test container Wine crashed at startup when run as root ("double free or corruption"); as a normal user
  it worked. That is the container, not the port.
- `RECOMP_WIN_PLACEHOLDER=0` turns the new reservation off, for comparison.
