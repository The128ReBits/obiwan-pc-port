# Ediciones e idiomas (Francia, Alemania, Italia) — análisis offline

Fecha: 2026-12-06. No se ha ejecutado el juego ni el lanzador. Las ISO se han
abierto solo en lectura (`tools/ediciones_iso.py`) y no se han modificado.
El 2026-12-07, con el OK del usuario, las originales se sustituyeron por las
ISO reducidas (ver «Reducir las ISO»).

## Conclusión

Francia, Alemania e Italia se pueden jugar igual que España: con el código
de la edición USA (`OBIWAN_CODE_DIR` → `game\usa`), los datos de su ISO
(`game\<edición>`) y su idioma Xbox (`RECOMP_XBOX_LANGUAGE`: fr 4, de 3,
it 6). Nada de lo comparado indica que los datos PAL necesiten código que
la USA no tenga. Las pruebas offline lo confirman, pero que voces,
subtítulos y menús salgan bien solo se ve jugando (ver el final).

## Inventario de las ISO

`tools/ediciones_iso.py` → `ediciones/<edición>.json` (ruta, sector, tamaño y
SHA-256 de cada archivo, y cabecera del XBE).

| Edición | Archivos | Datos | Title ID | Región | SHA-256 del XBE |
|---|---:|---:|---|---|---|
| usa | 8383 | 2,06 GB | 4C410001 | 0x1 | 3511048a…da53 |
| europe | 8383 | 2,06 GB | 4156000F | 0x4 | fedbc1c6…7e55 |
| spain | 8411 | 2,05 GB | 45410022 | 0x4 | 1876dad8…0cd2 |
| france | 8410 | 2,06 GB | 5553000F | 0x4 | a40c76fb…24ae |
| germany | 8410 | 2,10 GB | 45410022 | 0x4 | d8f7f9bb…01a6 |
| italy | 8411 | 2,14 GB | 43540001 | 0x4 | 2c048fc5…6387 |

(GB = 2^30 bytes, como los muestra el Explorador de Windows.) Cada ISO ocupa
7.825.162.240 bytes (7,29 GB); las seis suman 46.950.973.440 bytes
(43,73 GB). Solo cortar la ISO tras el último archivo la dejaría en
3,27 GB, porque deja dentro el relleno aleatorio. Contenido único entre las seis ediciones (dedupe por SHA-256):
4,68 GB; usa+es+fr+de+it: 4,67 GB; usa+fr: 2,67 GB. Lo que se hizo al final
con las ISO está en «Reducir las ISO».

Alemania tiene el mismo title ID que España, pero otro XBE: se distinguen
por SHA-256 y tamaño, como hace `aj_edicion_xbe`.

## Qué cambia cada edición frente a la USA

`tools/comparar_ediciones.py` → `ediciones/comparacion.txt`.

- **Ningún archivo USA falta en ninguna edición PAL.**
- Archivos que solo están en las PAL: wav de `Ithorian`,
  `male1/MA336x1089.WAV`, `no08g03a.wav` y `vssver.scc` (restos de
  SourceSafe). España tiene además `intro.tbm` e Italia un
  `snapshot/__l01_4a_ss.wav old`. Van en la carpeta de datos de su edición,
  así que el juego los encuentra si algún dato PAL los pide.
- Lo que cambia en fr/de/it son voces (`data/voice/*.wav`), los dos
  `.bndl` de la raíz, el audio y los diálogos de las cinemáticas
  (`snapshot/*.wav`, `*.dlg`), 26 `.swf` de menús, 8 a 12 `.script`, 3 `.dlg`
  y 2 `.dds` (`intro.dds`, `data/dds/openCrawl_galaxy.dds`).

| Frente a USA | Iguales | Distintos | Solo en la edición | Bytes propios |
|---|---:|---:|---:|---:|
| europe | 8378 | 5 | 0 | 5 MB |
| spain | 5975 | 2408 | 28 | 678 MB |
| france | 5999 | 2384 | 27 | 683 MB |
| germany | 6050 | 2333 | 27 | 723 MB |
| italy | 5981 | 2402 | 28 | 774 MB |

## Formatos de datos

`tools/formatos_ediciones.py` → `ediciones/formatos.txt`.

- **Audio**: las PAL usan PCM 16 bits mono a 22.050 Hz, Xbox ADPCM (formato
  105, 4 bits) a 22.050 Hz y, en 6 voces francesas, PCM a 44.100 Hz. La USA
  ya trae los tres: (105,1,22050,4) ×2574, (1,1,22050,16) ×2297 y
  (1,1,44100,16) ×18, entre otros. Los `snapshot/*.wav` usan un formato
  propio sin RIFF que la USA también usa. **Ningún formato de audio nuevo.**
- **Bundles** (`crawl.bndl` y el otro `.bndl` de la raíz): las PAL escriben
  `BUNDLE n` (n = número de entradas) y la USA `BUNDLE` sin número. El
  lector del código USA (`recomp_0111.c`, `loc_002C3A09`, líneas
  ~21307-21376) lee una palabra con `sub_002D169A(fh, "%s")`, la compara
  con `"BUNDLE"` (`repe cmpsb` de 7 bytes contra 0x3E2FF0) y luego lee un
  `%d`: si es mayor que 0 lo usa para el paso de la barra de progreso.
  **El formato PAL es válido para el código USA.**
- **Scripts**: mismo formato. La USA ya usa comentarios `/* */`.
- **dlg**: binarios cuya primera palabra es un contador. Cambia el contador
  (textos de otra longitud), no la estructura. Europe usa los `.dlg` y
  `snapshot` USA sin cambios, así que la sincronía de los diálogos no
  depende de la región.
- **Bytes ≥ 0x80** (acentos): solo en `dlg` (53-54 archivos) y en 2 a 4
  `.script` por edición. Que el juego tenga esos glifos en sus fuentes
  solo se ve jugando.

## Menús Flash (ActionScript)

`tools/swf_acciones.py` → `ediciones/swf_acciones.txt`. Saca las cadenas de
las acciones (ConstantPool, Push, GetURL), también dentro de los sprites, de
cada `.swf` que difiere de la USA.

- Cada una de es/fr/de/it cambia 26 de los 28 `.swf`. En 25 solo cambian
  textos: no aparece ningún identificador nuevo ni desaparece ninguno. El
  otro tiene exactamente las mismas cadenas de acción.
- No hay ningún `FSCommand` (la USA tampoco usa ninguno). Los menús PAL no
  piden nada al ejecutable que la USA no pida.

## Europe frente a USA (5 archivos)

- `default.xbe` e `intro.dds`.
- `mainmenu.swf` y `start.swf`: imagen y forma distintas, mismas cadenas de
  acción. El `start.swf` de Europe es el mismo en todas las PAL.
- `data/scripts/l03_8b.script`: las PAL comentan con `/* */` las líneas
  419-430 de la USA.

Europe tiene los textos en inglés, igual que la USA, así que no aporta
idioma. Sigue como estaba, sin build (`build` NULL): el lanzador la rechaza
con su mensaje.

## XBE (secciones)

`comparacion.txt`, sección «Secciones de código/datos»:

- Francia e Italia: `.text` y las bibliotecas iguales a las de España; solo
  cambian `.rdata` y `.data`.
- **Alemania es otra build**: `.text`, `D3D`, `D3DX`, `XGRPH`, `DSOUND` y
  `XPP` distintos de España. No afecta, porque se juega con el XBE USA, pero
  si algún día se portara el XBE PAL propio, Alemania sería un caso aparte.
- Ni el XBE USA ni el francés contienen cadenas de idioma: el idioma lo
  decide el dato (`RECOMP_XBOX_LANGUAGE`) y los archivos que se cargan.
- `kernel_xbox.c:203-210` acepta idiomas Xbox del 1 al 9.

## Cambios

- `tools/obiwan_ajustes.h`:
  - `[Language] edicion` admite `usa;europe;spain;france;germany;italy`.
  - Nuevas entradas en `aj_ediciones` para france (idioma 4), germany (3) e
    italy (6). Cada una lleva el SHA-256, el tamaño y el title ID de su XBE;
    la build `obiwan-claude-completo-9`, las partidas en una carpeta propia
    y `edicion_codigo = "usa"`.
- `tools/lanzador_obiwan_completo9.c`: los dos mensajes de error que decían
  «España» ahora nombran la edición elegida.
- `tools/configurador_obiwan_textos.h`: `T_NOTA_EDICIONES` en los 5 idiomas
  ya habla de castellano, francés, alemán e italiano.
- Ejecutables de herramientas recompilados (los anteriores están en
  `backup_exes_antes_idiomas/`):

| Archivo | SHA-256 |
|---|---|
| Obi-Wan.exe | bd90b72ad81f394f59e43f7108327c42122594de54b290d1b0026e29c46e2ea1 |
| Jugar Obi-Wan.exe | 94ef8f9d5788b4c7c87588bfc970cc5db463b374856ad1b3fc591810b33a2c34 |
| Configurar Obi-Wan.exe | f3436c84ea1ae841540bbe95e8973ec06606d6bfc3643fbbf4a405c4af4adf85 |

El juego (`obiwan_recomp.exe`, b96eea8c…7d25) no cambia: el idioma lo
eligen el lanzador y el configurador.

## Prueba offline: `ediciones_test/`

`build_test_ediciones.cmd` compila `test_ediciones.c` (cl /W4 /WX).
Incluye `tools/obiwan_ajustes.h` tal cual y replica el paso 3 del lanzador
(líneas 377-425 y 479). Se ejecutó sobre los 6 XBE reales, extraídos de las
ISO a una carpeta temporal (`extraer_xbe.py`, SHA comprobado), que se borró
al terminar.

**Resultado: 181 bien, 0 mal** (`logs/test_ediciones.txt`).

- La tabla: ids, SHA y carpetas de partidas únicos; `edicion_codigo`
  apunta a la USA, que tiene build propia; idiomas usa 1, eu 1, es 5, fr 4,
  de 3, it 6.
- `aj_edicion_xbe` reconoce cada uno de los 6 XBE reales como su edición.
- La opción `[Language] edicion` acepta los 6 ids (también en mayúsculas),
  rechaza «klingon» y vale `usa` por defecto.
- `aj_cargar` de un ini con `edicion = spain|france|germany|italy` lo lee
  sin avisos.
- Lanzador:
  - Con las 6 ediciones importadas, europe se rechaza (sin build).
    es/fr/de/it usan `dev\game\usa` como código y el idioma 5/4/3/6.
  - Casos que deben fallar, y fallan con el mensaje correcto: Alemania sin
    la USA, una carpeta «usa» con el XBE de España, una carpeta «france»
    con el XBE de Italia, e Italia sin importar.
  - Mixto: Italia en la instalación y la USA en dev → arranca con idioma 6.

## Reducir las ISO

Las ISO originales son copias completas del DVD: llevan delante la partición
de vídeo y, en la del juego, mucho relleno aleatorio. El juego solo necesita
los archivos. `tools/reducir_iso.py` hace con cada una una xiso compacta (el
formato habitual de las ISO de Xbox sin partición de vídeo):

- partición del juego en el byte 0 (sectores 0-31 a cero y el descriptor de
  volumen original en el sector 32, con el sector de la raíz al día);
- las tablas de directorio originales byte a byte. Solo cambia el primer
  sector de cada entrada; los archivos y directorios vacíos apuntan al 0;
- los archivos seguidos, en su orden original y alineados a sector.

La original solo se lee. La nueva se escribe como `.partial` y solo se
renombra si, leída otra vez desde el disco, tiene los mismos archivos (ruta,
tamaño y SHA-256) que el inventario de la original. Junto a cada una queda
`<edición>.json` (log: `logs/reducir_iso.txt`).

Resultado (GB = 2^30). Se crearon en `iso_reducidas/`; ahora están en la
carpeta de ISO del usuario, con el nombre de la original:

| ISO | Bytes | GB | SHA-256 |
|---|---:|---:|---|
| Star Wars - Obi-Wan (USA).iso | 2.220.613.632 | 2,07 | 2e2bc238…db92 |
| Star Wars - Obi-Wan (Europe).iso | 2.220.617.728 | 2,07 | 3a04ae28…2b2d |
| Star Wars - Obi-Wan (Spain).iso | 2.210.818.048 | 2,06 | 0e75176f…5c63 |
| Star Wars - Obi-Wan (France).iso | 2.217.936.896 | 2,07 | 0f659a27…1f3a |
| Star Wars - Obi-Wan (Germany).iso | 2.262.241.280 | 2,11 | 055b6128…ccf6 |
| Star Wars - Obi-Wan (Italy).iso | 2.307.272.704 | 2,15 | e72e5a5e…0b78 |

Las seis ocupan 12,52 GB frente a 43,73 GB de las originales: 31,21 GB
menos. Sin Europe, que no aporta idioma, serían 10,45 GB. Los SHA-256
completos están en `iso_reducidas/<edición>.json`.

Durante las pruebas las originales no se tocaron: mismo tamaño y misma fecha
que cuando se inventariaron. Después, el 2026-12-07 y con el OK del usuario,
se sustituyeron una a una. Antes se comprobó que cada reducida tenía el
SHA-256 de su json. Luego se renombró la original, se movió la reducida a su
sitio y se comprobó el tamaño; solo entonces se borró la original. Por
último se volvió a comprobar el SHA-256 de las seis en su sitio nuevo. El
espacio libre en C: pasó de 282 a 326 GB. Las originales ya no existen. Lo
que se sabía de ellas (archivos, sectores, SHA-256) sigue en
`ediciones/<edición>.json`.

### Pruebas

- **Importador del configurador** (`iso_test/`). `test_importar_iso.c`
  incluye `tools/configurador_obiwan_tareas.inc` sin cambios, con el mismo
  preámbulo que `configurador_obiwan.c`, y lo compila `cl /W4 /WX`.
  **59 bien, 0 mal** (`logs/test_importar_iso.txt`):
  - las 12 ISO se identifican: la reducida en la partición 0, la original en
    0x18300000, la misma edición, el mismo número de archivos y el mismo
    SHA-256 de XBE;
  - la USA reducida se importa entera (8383 archivos) y Francia después
    (8410). De Francia, 5999 archivos quedan como enlaces duros a los de la
    USA (1,42 GB): la carpeta de Francia solo ocupa unos 660 MB propios;
  - repetir la importación de Francia da «ya importada»;
  - `verificar` da 8383/8383 y 8410/8410 bien;
  - una reducida cortada a 64 MB se rechaza con «archivo fuera de la ISO» y
    no deja carpetas;
  - `comparar_extraccion.py`: el `EXTRACCION.json` de la USA y el de Francia
    coinciden archivo a archivo (ruta, tamaño, SHA-256) con el inventario de
    la ISO original. 0 faltan, 0 sobran, 0 distintos.
- **Lector del instalador** (`iso_test/comprobar_instalador_iso.py`). Importa
  `tools/instalar_obiwan.py` sin ejecutar su `main()` y llama a `open_iso()`,
  lo mismo que hace `--comprobar-iso` desde `setup_obiwan.c`. **9 bien,
  0 mal** (`logs/test_instalador_iso.txt`):
  - la USA reducida se acepta en la partición 0, con la misma lista de
    archivos (ruta y tamaño) que la original;
  - las otras cinco se rechazan igual que sus originales, porque el
    instalador solo admite la USA. Las PAL entran por el configurador;
  - los 8383 archivos leídos con `Xdvdfs.copy()` (lo que usa la extracción)
    tienen el SHA-256 del inventario.

### Límites

- No son volcados exactos del DVD: falta la partición de vídeo y el relleno.
  Sirven para este port y para lo que lea xiso, pero no para comprobar el
  disco contra redump. Las originales se borraron: para tener otra vez el
  volcado exacto hay que volver a volcar el disco.
- `test_importar_iso` y `comprobar_instalador_iso.py` piden la carpeta de las
  originales para comparar. Ya no se pueden repetir tal cual.
- No se han probado con xemu ni con extract-xiso; solo con los lectores de
  este repo (el del configurador, el del instalador y el de la auditoría).
- `verificar` y la lectura del instalador pueden haber leído de la caché de
  Windows (6,1 s, 4,8 s y 2,7 s para unos 2 GB). La comparación con el
  inventario no depende de eso: el inventario se sacó de las originales.

## Requiere partida (no demostrable offline)

- Que las voces francesas, alemanas e italianas suenen en su sitio, incluido
  el ADPCM en las voces que la USA tiene en PCM.
- Que los subtítulos y los menús muestren bien los acentos (é, è, à, ü, ö,
  ß, ì…). Los textos los traen los datos; los glifos dependen de las fuentes
  del juego.
- El efecto del idioma Xbox 3/4/6 en el código USA (qué textos internos
  cambia, si cambia alguno).
- Cinemáticas con `.dlg` PAL: sincronía de subtítulos con el audio.
- Con España pasa lo mismo: tampoco está verificada jugando.

Nota: `README.md:58` y las notas de la versión publicada dicen que solo se
admite la USA. No se han tocado (no hay publicación en esta tarea).
