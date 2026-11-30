# Estado de los fallos — versión 0.3.0 (rama integracion/fusion-20261130)

Leyenda: **[H]** comprobado con medida, log o captura · **[C]** solo comprobado en código o compilación ·
**[Hip]** hipótesis sin comprobar · **[P]** pendiente de prueba en juego.

## Arreglados

| Fallo | Arreglo | Evidencia |
|---|---|---|
| Pantano de Jin'ha (L02_1a) plano, gris verdoso, rocas en blanco; corrupción en 11 de 27 niveles | `RECOMP_FIX_PB_GET_LIVE` | [H] barrido de 27 niveles, `PB_BOUNDS` 0 en todos; A/B sin coste de fps |
| SA_05 y L05_7 se cerraban leyendo 0x84010000 | `RECOMP_FIX_GPU_SURFACE_BOUNDS` (preventivo) | [H] 90 s cada uno, 0 FATAL; el aviso nunca saltó, la causa exacta es [Hip] |
| Nivel con mucho audio a ~32 fps (d24) | `RECOMP_APU_IDLE_SCAN` | [H] 31,6 → ~88 fps |
| WBINVD sin traducir (RECOMP_UNIMPL) | `fix_legacy_fences` en el generador | [C] el generador lo reescribe; ahora antes de marcar la generación como terminada |
| CopyRects podía expulsar su propio origen con la caché llena | caché de superficies (Codex) | [C] prueba sintética con 48 superficies y 500 000 consultas |
| Triángulos rojos en Escape | (Codex, anterior) | [H] capturas revisadas sin triángulos |
| Reflejos del agua leídos como textura plana (L01, L03) | `RECOMP_FIX_CUBE_REFLECT` | [C] compila; el color de L03_6a encaja con este material [Hip]; [P] verlo en juego |
| Sombra de Obi-Wan despegada de los pies | `ZBIAS_UNITS/SLOPE/FLOAT` | [C]; el usuario vio mejora parcial («no tan fuertes») |
| Ventana que se cerraba y reabría al cambiar de nivel | (publicado antes) | [H] |
| Configuración → juego en dos ventanas | `Obi-Wan.exe` (ventana única) | [C] compila; [P] continuidad, foco, mando y vuelta al menú en juego |

## Abiertos

| Fallo | Estado | Qué falta |
|---|---|---|
| Parpadeo ocasional en Escape | sin reproducir en capturas | sesión de juego con log y F12 en el momento |
| Cascada del pantano de Jin'ha (píxeles verdes, Obi Comp #7) | [Hip] relacionado con `CUBE_REFLECT` | captura en juego |
| Destello de la cinemática inicial antes de un nivel | no reproducido | saber qué nivel o un vídeo |
| Borde duro del agua de L03_6a | sin causa conocida | F12 frente a la escalera |
| Sombras de L03: fallos menores | mejora parcial | comparar con `RECOMP_FIX_ZBIAS_FLOAT=0` |
| Saltar sobre el agua | [Hip] lógica del juego | sin investigar |
| Menú caro en CPU: espera `sub_003705B0` / sitio `00370913` | [H] ~95 % de las muestras del hilo principal en la espera (perfil de otro motor) | ver «Menú» abajo |
| Combate limitado por CPU (~7–8 ms/frame) | [H] perfil | acelerar el código recompilado; no es de dibujo |

## Menú: espera 00370913 (pendiente de diseño)

La rutina D3D 003708B0 espera en 00370913 a la marca más reciente del dispositivo cuando un búfer de vértices está
ocupado. El ejecutor copia vértices e índices al consumir la cola, después de que el juego publique. Adelantar el GET o
confirmar la marca antes de consumir permitiría que el juego pise memoria en uso. La alternativa segura es copiar el
rango de vértices e índices al publicar y registrar sus dependencias, respetando el orden de la cola, los semáforos y
los rangos. Procesar la cola en el mismo hilo bajó de 76,2 a 45,3 fps [H], así que queda descartado. No hay cambio en
esta versión. Para medirlo hacen falta A/B con el mismo exe.

## Descartado

- `RECOMP_APU_IRQ_HOLDOFF`: sin efecto; no está en el código integrado.
- SA_09 (d27): el bot de pruebas muere; es del guion de prueba, no un fallo gráfico.
- d24 y d12: el bot abre el menú de pausa; es del guion.
