# Tarea 3 · Copia de vértices en BlockOnResource

`RECOMP_BLOCKRES_SNAPSHOT=1` habilita el candidato. Ante un bloqueo de un VB ocupado desde `D3DVertexBuffer_Lock`, valida el rango escrito por el juego y las órdenes pendientes. Si el motor puede conservar los vértices, envía el pushbuffer usando la ruta nativa de `CDevice_KickOff`, guarda la versión de los bytes y devuelve por la misma ruta abreviada que `RECOMP_BLOCKRES_LASTUSE`. Si el motor rechaza la copia, se ejecuta la espera original. Si ambos candidatos están activos, el salto por última lectura conserva prioridad cuando el push ya está inactivo.

## Hilos, vida útil y límites

- El hilo D3D intenta tomar un SRW lock en modo exclusivo. Bajo ese lock valida el tramo, reserva memoria, publica el PUT con el helper nativo de KickOff y copia los vértices antes de devolver el control al invitado. El ejecutor toma el mismo lock para registrar BEGIN y mientras consume END, incluidos los trabajadores de vértices. La copia y sus metadatos quedan visibles antes de permitir esas lecturas.
- Cada versión queda vinculada al último END completo antes de su PUT. El GET vivo identifica ese END cuando se ejecuta aunque las publicaciones de PUT se agrupen. Al terminar la última draw que podía usar la versión, el motor libera su espacio. Para copias pendientes que se solapan, cada byte procede de la versión más antigua que lo cubre. La lectura escalar, el plan de vértices y la subida rápida de D3D11 comparten esa regla.
- El pool circular tiene 8 MiB totales, 256 KiB por copia y hasta 256 versiones simultáneas. Para un bloqueo de tamaño cero, se toma el resto de la asignación contigua. Cada copia conserva la alineación de los datos. El pico recoge también el espacio de alineación y el relleno circular.
- El candidato requiere ejecutor TT/D3D11, GET vivo, recorrido por segmentos y KickOff nativo. Una primera copia parte de un tramo previo consumido. Los envíos siguientes pueden encadenarse desde un PUT validado. Para una vuelta se comprueban el JUMP a la base, los límites del anillo y que GET quede fuera del espacio que se volverá a publicar. Un CALL, un paquete o una draw parcial, cursores incoherentes, contención, rango inválido y falta de espacio conservan la espera original.
- Con `RECOMP_BLOCKRES_DIAG=1`, la línea `[BLOCKRES] snapshot` incluye aceptadas, rechazos por motivo, `copia_B_s` y `pico_pool_B`. Las vueltas del anillo se cuentan aparte en el diagnóstico de push pendiente para evitar que una resta de cursores hacia atrás infle la media de bytes.

## Verificación offline

Ambos scripts terminaron con código 0. `blockres` emitió 29 líneas PASS. `jinha5h` emitió 83, incluidas las 29 de `blockres` que ejecuta al final. El mínimo del encargo era 74. También se compiló el `submit_gpu.c` de producción por separado con MSVC x64 y su cabecera generada.

El banco de BlockRes usa los cuerpos XDK y las funciones de producción para validar tramos, consumir END y leer vértices. Simula las publicaciones de DMA_GET y el destino de subida D3D11. La batería de Jinha compila el ejecutor TT completo. Para la entrada XDK se usó la ruta de lectura de `recomp/gen` del worktree de integración que ya traía el script, porque ese directorio no está generado en este worktree.

## Medición en el juego

Claude puede comparar `ventana-2.sh diag` con `ventana-2.sh snap` en la misma pantalla y con la misma configuración. Medir FPS, percentiles 95 y 99 del tiempo de cuadro, número y tiempo de las esperas originales, tiempo total de los locks de VB, aceptaciones, rechazos por motivo, bytes copiados por segundo y pico del pool. Revisar visualmente el menú y una escena de entrenamiento que recicle VBs para detectar vértices incorrectos o parpadeos. El rendimiento y la fidelidad visual en partida quedan pendientes.

El sandbox denegó la creación de `index.lock` del worktree. La entrega usa `codex-tarea-3.bundle`, con dos commits de `codex/tarea-3` sobre `80b4685`.

### Salida completa de blockres

`cmd /c work\xboxrecomp-claude-completo9\tests\blockres\run_all.cmd` · código 0

```text
pruebas.c
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS snapshot apagado: draw encolada conserva la espera y PUT
PASS modo off
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
  [BLOCKRES] tid 2976 ventana_ms 1066 llamadas 17 ocupadas 16 libres 1 original_ms 17.00 ultima_ejecutada 8 pendiente 1 desconocida 7 evitables 4 omitidas 0 | llamadas/ocupadas/libres/original_ms/evitables VB 12/11/1/12.00/4 IB 1/1/0/1.00/0 TEX 3/3/0/3.00/0 SURF 1/1/0/1.00/0 OTRO 0/0/0/0.00/0
  [BLOCKRES] desconocida_por sin_lock 0 recurso 0 esp 0 ret 0 size0 0 rango 1 sello 1 | ocupadas_con_push_inactivo 6 | push_no_inactivo dev 0 sin_enviar 0 (media 0 B) motor 4 sufijo 1 vueltas 0
  [VBLOCK] tid 2976 per 1066 ms: vb_lock block 15 free 3 in 48.00 ms | blockres from vb 15 15.00 ms, other 2 2.00 ms, peak 1.000 ms
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS modo diag
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS modo lastuse
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
  [BLOCKRES] tid 21856 ventana_ms 1066 llamadas 17 ocupadas 16 libres 1 original_ms 13.00 ultima_ejecutada 8 pendiente 1 desconocida 7 evitables 4 omitidas 4 | llamadas/ocupadas/libres/original_ms/evitables VB 12/11/1/8.00/4 IB 1/1/0/1.00/0 TEX 3/3/0/3.00/0 SURF 1/1/0/1.00/0 OTRO 0/0/0/0.00/0
  [BLOCKRES] desconocida_por sin_lock 0 recurso 0 esp 0 ret 0 size0 0 rango 1 sello 1 | ocupadas_con_push_inactivo 6 | push_no_inactivo dev 0 sin_enviar 0 (media 0 B) motor 4 sufijo 1 vueltas 0
  [VBLOCK] tid 21856 per 1066 ms: vb_lock block 15 free 3 in 48.00 ms | blockres from vb 15 15.00 ms, other 2 2.00 ms, peak 1.000 ms
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS modo both
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
  [BLOCKRES] tid 9080 ventana_ms 1221 llamadas 53 ocupadas 53 libres 0 original_ms 14.00 ultima_ejecutada 5 pendiente 1 desconocida 47 evitables 1 omitidas 39 | llamadas/ocupadas/libres/original_ms/evitables VB 52/52/0/13.00/1 IB 0/0/0/0.00/0 TEX 1/1/0/1.00/0 SURF 0/0/0/0.00/0 OTRO 0/0/0/0.00/0
  [BLOCKRES] desconocida_por sin_lock 0 recurso 0 esp 0 ret 0 size0 0 rango 0 sello 46 | ocupadas_con_push_inactivo 1 | push_no_inactivo dev 1 sin_enviar 0 (media 0 B) motor 41 sufijo 8 vueltas 1
  [BLOCKRES] snapshot aceptadas 39 rechazadas modo 2 dispositivo 1 rango 1 pendiente 1 ejecutor 1 cursor 1 segmento 3 sin_draw 1 pool 1 envio 1 | copia_B_s 7111844 pico_pool_B 8388608
PASS snapshot de VB entero, ABI y KickOff, lecturas antiguas y nuevas en CPU y copia D3D11
PASS dos versiones encadenadas, rango parcial y prioridad por byte con PUT coalescido
PASS wrap por JUMP con dos PUT y dos versiones, incluida la draw de la vuelta nueva
PASS rechazo seguro en DMA, PUT incoherente, VB pendiente, rango, paquete/draw parcial y fallo de KickOff
PASS pool real de 8 MiB lleno, espera original, reciclado circular y liberacion completa
PASS publicacion y lectura desde dos hilos, y espera original si END tiene el lock
PASS contadores por motivo, ancho de banda y pico del pool
PASS modo snapshot
```

### Salida completa de jinha5h

`cmd /c work\xboxrecomp-claude-completo9\tests\jinha5h\run_all.cmd` · código 0

```text
pruebas.c
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
scanout warp
PASS a: base scanout clear-only -> 0000FF/000000 (scanout=1); last RGB geometry -> 00FF00
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
scanout hardware
PASS a: base scanout clear-only -> 0000FF/000000 (scanout=1); last RGB geometry -> 00FF00
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
scanout warp
PASS a: base scanout clear-only -> 00FF00/00FF00 (scanout=0); last RGB geometry -> 00FF00
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
scanout hardware
PASS a: base scanout clear-only -> 00FF00/00FF00 (scanout=0); last RGB geometry -> 00FF00
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
aliadas warp
PASS b: pitch 2560/2688, 640x480/672x496, allocation 1/2; center=0000FF,00FF00,00FF00
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
aliadas hardware
PASS b: pitch 2560/2688, 640x480/672x496, allocation 1/2; center=0000FF,00FF00,00FF00
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
orden warp
PASS c: 1x clear draw blit resolve present -> 00FF00
PASS c: 1x clear blit draw resolve present -> 0000FF
PASS c: 1x clear draw blit clear resolve present -> FF0000
PASS c: 1x clear draw resolve draw(dst) blit present -> 00FF00
PASS c: 1x clear draw blit draw(dst) present -> FF0000
PASS c: 4x clear draw blit resolve present -> 00FF00
PASS c: 4x clear blit draw resolve present -> 0000FF
PASS c: 4x clear draw blit clear resolve present -> FF0000
PASS c: 4x clear draw resolve draw(dst) blit present -> 00FF00
PASS c: 4x clear draw blit draw(dst) present -> FF0000
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
orden hardware
PASS c: 1x clear draw blit resolve present -> 00FF00
PASS c: 1x clear blit draw resolve present -> 0000FF
PASS c: 1x clear draw blit clear resolve present -> FF0000
PASS c: 1x clear draw resolve draw(dst) blit present -> 00FF00
PASS c: 1x clear draw blit draw(dst) present -> FF0000
PASS c: 4x clear draw blit resolve present -> 00FF00
PASS c: 4x clear blit draw resolve present -> 0000FF
PASS c: 4x clear draw blit clear resolve present -> FF0000
PASS c: 4x clear draw resolve draw(dst) blit present -> 00FF00
PASS c: 4x clear draw blit draw(dst) present -> FF0000
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
presion_epoch warp
[FIX] RECOMP_GSURF_KEEP_EPOCH on (candidate, Jin'ha)
PASS d-epoch: 1 casters, 56 effect targets -> 58 distinct, world kept (center 00FF00), LRU again next epoch
PASS d-epoch: 4 casters, 56 effect targets -> 61 distinct, world kept (center 00FF00), LRU again next epoch
PASS d-epoch: 16 casters, 56 effect targets -> 73 distinct, world kept (center 00FF00), LRU again next epoch
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
presion_epoch hardware
[FIX] RECOMP_GSURF_KEEP_EPOCH on (candidate, Jin'ha)
PASS d-epoch: 1 casters, 56 effect targets -> 58 distinct, world kept (center 00FF00), LRU again next epoch
PASS d-epoch: 4 casters, 56 effect targets -> 61 distinct, world kept (center 00FF00), LRU again next epoch
PASS d-epoch: 16 casters, 56 effect targets -> 73 distinct, world kept (center 00FF00), LRU again next epoch
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
presion warp
PASS d: 1 casters, 47 effect targets -> 49 distinct incl. screen (48 live), current epoch evicted, center 00FF00 -> 000000, guest marker=00FFFF
PASS d: 4 casters, 44 effect targets -> 49 distinct incl. screen (48 live), current epoch evicted, center 00FF00 -> 000000, guest marker=00FFFF
PASS d: 16 casters, 32 effect targets -> 49 distinct incl. screen (48 live), current epoch evicted, center 00FF00 -> 000000, guest marker=00FFFF
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
presion hardware
PASS d: 1 casters, 47 effect targets -> 49 distinct incl. screen (48 live), current epoch evicted, center 00FF00 -> 000000, guest marker=00FFFF
PASS d: 4 casters, 44 effect targets -> 49 distinct incl. screen (48 live), current epoch evicted, center 00FF00 -> 000000, guest marker=00FFFF
PASS d: 16 casters, 32 effect targets -> 49 distinct incl. screen (48 live), current epoch evicted, center 00FF00 -> 000000, guest marker=00FFFF
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
sonda warp
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=28488 qpc=264734814158 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=28488 qpc=264734817255 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=28488 qpc=264734819133 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152}
  [STAGEPROBE] pid=28488 qpc=264734826036 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000}
  [STAGEPROBE] pid=28488 qpc=264734908156 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=28488 qpc=264734910053 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=28488 qpc=264734911940 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda SDR BGRA8 1x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=28488 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=28488 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
sonda warp
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=25420 qpc=264735427205 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=25420 qpc=264735432217 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=25420 qpc=264735434193 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152}
  [STAGEPROBE] pid=25420 qpc=264735441437 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000}
  [STAGEPROBE] pid=25420 qpc=264735533646 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=25420 qpc=264735535606 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=25420 qpc=264735537467 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda SDR BGRA8 4x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=25420 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=25420 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
sonda warp
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=30084 qpc=264736154907 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=30084 qpc=264736158142 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=30084 qpc=264736160158 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=scrgb,clase=uniforme,l=2.1445,sd=0.0000,rgb=0.0000/2.9984/0.0000,hud_l=2.1445,hud_r=2.1445}
  [STAGEPROBE] pid=30084 qpc=264736165724 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=scrgb,clase=ok,l=1.0722,sd=0.8656,rgb=0.0000/1.4992/0.0000,hud_l=0.6375,hud_r=2.9984}
  [STAGEPROBE] pid=30084 qpc=264736315933 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=30084 qpc=264736317721 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=30084 qpc=264736319387 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda scRGB FP16 1x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=30084 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=30084 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: Microsoft Basic Render Driver
sonda warp
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=28556 qpc=264737164359 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=28556 qpc=264737168037 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=28556 qpc=264737169989 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=scrgb,clase=uniforme,l=2.1445,sd=0.0000,rgb=0.0000/2.9984/0.0000,hud_l=2.1445,hud_r=2.1445}
  [STAGEPROBE] pid=28556 qpc=264737176058 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=scrgb,clase=ok,l=1.0722,sd=0.8656,rgb=0.0000/1.4992/0.0000,hud_l=0.6375,hud_r=2.9984}
  [STAGEPROBE] pid=28556 qpc=264737332853 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=28556 qpc=264737334964 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=28556 qpc=264737336808 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda scRGB FP16 4x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=28556 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=28556 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
sonda hardware
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=6400 qpc=264739854546 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=6400 qpc=264740349316 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=6400 qpc=264740353766 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152}
  [STAGEPROBE] pid=6400 qpc=264740355171 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000}
  [STAGEPROBE] pid=6400 qpc=264740358932 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=6400 qpc=264740359643 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=6400 qpc=264740362842 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda SDR BGRA8 1x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=6400 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=6400 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
sonda hardware
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=29784 qpc=264742627309 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=29784 qpc=264743020322 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=29784 qpc=264743026902 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152}
  [STAGEPROBE] pid=29784 qpc=264743028257 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000}
  [STAGEPROBE] pid=29784 qpc=264743035820 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722}
  [STAGEPROBE] pid=29784 qpc=264743037882 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=29784 qpc=264743042283 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda SDR BGRA8 4x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=29784 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=29784 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
sonda hardware
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=24764 qpc=264745390656 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=24764 qpc=264745787067 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=24764 qpc=264745793415 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=scrgb,clase=uniforme,l=2.1445,sd=0.0000,rgb=0.0000/2.9984/0.0000,hud_l=2.1445,hud_r=2.1445}
  [STAGEPROBE] pid=24764 qpc=264745794760 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=scrgb,clase=ok,l=1.0722,sd=0.8656,rgb=0.0000/1.4992/0.0000,hud_l=0.6375,hud_r=2.9984}
  [STAGEPROBE] pid=24764 qpc=264745802675 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=24764 qpc=264745803465 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=24764 qpc=264745807284 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda scRGB FP16 1x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=24764 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=24764 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
  [D3D11] shader compiler: d3dcompiler_47.dll
  [D3D11] texture filtering: mipmaps on, anisotropic x1
adapter: NVIDIA GeForce RTX 5070 Ti
sonda hardware
DXGI Present: 0x087A0001 (hidden composition)
  [STAGEPROBE] pid=21136 qpc=264748031405 flip=1 frame=0 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=1 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=21136 qpc=264748419330 flip=2 frame=1 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=2 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=21136 qpc=264748426050 flip=3 frame=2 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=3 draws=0 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} resolve={fmt=bgra8,clase=uniforme,l=0.7152,sd=0.0000,rgb=0.0000/1.0000/0.0000,hud_l=0.7152,hud_r=0.7152} dxgi={fmt=scrgb,clase=uniforme,l=2.1445,sd=0.0000,rgb=0.0000/2.9984/0.0000,hud_l=2.1445,hud_r=2.1445}
  [STAGEPROBE] pid=21136 qpc=264748427403 flip=4 frame=3 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=4 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} dxgi={fmt=scrgb,clase=ok,l=1.0722,sd=0.8656,rgb=0.0000/1.4992/0.0000,hud_l=0.6375,hud_r=2.9984}
  [STAGEPROBE] pid=21136 qpc=264748434422 flip=5 frame=4 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=5 draws=3 clears=1 huecos=0 ocupadas=0 antes={fmt=bgra8,clase=ok,l=0.3576,sd=0.2887,rgb=0.0000/0.5000/0.0000,hud_l=0.2126,hud_r=1.0000} resolve={fmt=bgra8,clase=azul,l=0.0722,sd=0.0000,rgb=0.0000/0.0000/1.0000,hud_l=0.0722,hud_r=0.0722} dxgi={fmt=scrgb,clase=azul,l=0.2165,sd=0.0000,rgb=0.0000/0.0000/2.9984,hud_l=0.2165,hud_r=0.2165}
  [STAGEPROBE] pid=21136 qpc=264748437863 flip=6 frame=5 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=6 draws=0 clears=1 huecos=1 ocupadas=1 antes={hueco} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
  [STAGEPROBE] pid=21136 qpc=264748439979 flip=7 frame=6 base=80100000 pitch=2560 present_pitch=2560 allocation_id=1 rgb_frame=7 draws=0 clears=1 huecos=1 ocupadas=1 antes={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} resolve={fmt=bgra8,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000} dxgi={fmt=scrgb,clase=negro,l=0.0000,sd=0.0000,rgb=0.0000/0.0000/0.0000,hud_l=0.0000,hud_r=0.0000}
PASS sonda scRGB FP16 4x: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; 45 Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush
  [GSURFEVICT] pid=21136 epoch=24 base=80100000 size=640x480 is_depth=0 age=47 live=48 allocation_id=23 rgb_frame=24
  [GSURFEVICT] pid=21136 epoch=24 base=80800000 size=256x256 is_depth=1 age=47 live=48 allocation_id=24 rgb_frame=0
PASS sonda eviction: RGB actual + zeta actual, 2 eventos
pruebas.c
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS snapshot apagado: draw encolada conserva la espera y PUT
PASS modo off
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
  [BLOCKRES] tid 13204 ventana_ms 1066 llamadas 17 ocupadas 16 libres 1 original_ms 17.00 ultima_ejecutada 8 pendiente 1 desconocida 7 evitables 4 omitidas 0 | llamadas/ocupadas/libres/original_ms/evitables VB 12/11/1/12.00/4 IB 1/1/0/1.00/0 TEX 3/3/0/3.00/0 SURF 1/1/0/1.00/0 OTRO 0/0/0/0.00/0
  [BLOCKRES] desconocida_por sin_lock 0 recurso 0 esp 0 ret 0 size0 0 rango 1 sello 1 | ocupadas_con_push_inactivo 6 | push_no_inactivo dev 0 sin_enviar 0 (media 0 B) motor 4 sufijo 1 vueltas 0
  [VBLOCK] tid 13204 per 1066 ms: vb_lock block 15 free 3 in 48.00 ms | blockres from vb 15 15.00 ms, other 2 2.00 ms, peak 1.000 ms
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS modo diag
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS modo lastuse
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
  [BLOCKRES] tid 25924 ventana_ms 1066 llamadas 17 ocupadas 16 libres 1 original_ms 13.00 ultima_ejecutada 8 pendiente 1 desconocida 7 evitables 4 omitidas 4 | llamadas/ocupadas/libres/original_ms/evitables VB 12/11/1/8.00/4 IB 1/1/0/1.00/0 TEX 3/3/0/3.00/0 SURF 1/1/0/1.00/0 OTRO 0/0/0/0.00/0
  [BLOCKRES] desconocida_por sin_lock 0 recurso 0 esp 0 ret 0 size0 0 rango 1 sello 1 | ocupadas_con_push_inactivo 6 | push_no_inactivo dev 0 sin_enviar 0 (media 0 B) motor 4 sufijo 1 vueltas 0
  [VBLOCK] tid 25924 per 1066 ms: vb_lock block 15 free 3 in 48.00 ms | blockres from vb 15 15.00 ms, other 2 2.00 ms, peak 1.000 ms
PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock
PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia
PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato
PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU
PASS modo both
  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)
  [BLOCKRES] tid 27516 ventana_ms 1221 llamadas 53 ocupadas 53 libres 0 original_ms 14.00 ultima_ejecutada 5 pendiente 1 desconocida 47 evitables 1 omitidas 39 | llamadas/ocupadas/libres/original_ms/evitables VB 52/52/0/13.00/1 IB 0/0/0/0.00/0 TEX 1/1/0/1.00/0 SURF 0/0/0/0.00/0 OTRO 0/0/0/0.00/0
  [BLOCKRES] desconocida_por sin_lock 0 recurso 0 esp 0 ret 0 size0 0 rango 0 sello 46 | ocupadas_con_push_inactivo 1 | push_no_inactivo dev 1 sin_enviar 0 (media 0 B) motor 41 sufijo 8 vueltas 1
  [BLOCKRES] snapshot aceptadas 39 rechazadas modo 2 dispositivo 1 rango 1 pendiente 1 ejecutor 1 cursor 1 segmento 3 sin_draw 1 pool 1 envio 1 | copia_B_s 7111844 pico_pool_B 8388608
PASS snapshot de VB entero, ABI y KickOff, lecturas antiguas y nuevas en CPU y copia D3D11
PASS dos versiones encadenadas, rango parcial y prioridad por byte con PUT coalescido
PASS wrap por JUMP con dos PUT y dos versiones, incluida la draw de la vuelta nueva
PASS rechazo seguro en DMA, PUT incoherente, VB pendiente, rango, paquete/draw parcial y fallo de KickOff
PASS pool real de 8 MiB lleno, espera original, reciclado circular y liberacion completa
PASS publicacion y lectura desde dos hilos, y espera original si END tiene el lock
PASS contadores por motivo, ancho de banda y pico del pool
PASS modo snapshot
```
