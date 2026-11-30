/* configurador_obiwan_textos.h -- textos de la ventana de "Configurar Obi-Wan.exe"
 * (Claude completo-4, 2026-11-06). UTF-8, compilar con /utf-8.
 *
 * Una fila por texto: TX(identificador, "español", "english").
 * Para añadir un idioma:
 *   1. añade una columna más a TODAS las filas de abajo (mismo orden que TX_IDIOMAS),
 *   2. añade su código a TX_IDIOMAS,
 *   3. añade el código a la lista de [Language] interfaz en tools/obiwan_ajustes.h
 *      ("es;en" -> "es;en;fr") y su nombre en las dos columnas de opciones.
 * No hace falta tocar el código. Los textos de cada ajuste (nombre y ayuda) viven
 * en tools/obiwan_ajustes.h (es y en); un idioma sin columna allí usa el inglés.
 * Los %ls, %d, %lu... son huecos que rellena el programa: mantenlos en el mismo orden. */

#ifndef TX_IDIOMAS
#define TX_IDIOMAS "es", "en"
#endif

#ifdef TX
/* ---- ventana ---- */
TX(T_TITULO,            "Configurar Obi-Wan", "Configure Obi-Wan")
TX(T_SUBTITULO,         "Star Wars: Obi-Wan · port de PC hecho por aficionados", "Star Wars: Obi-Wan · fan-made PC port")
TX(T_NAV_JUGAR,         "Jugar", "Play")
TX(T_NAV_PANTALLA,      "Pantalla", "Display")
TX(T_NAV_GRAFICOS,      "Gráficos", "Graphics")
TX(T_NAV_AUDIO,         "Audio", "Audio")
TX(T_NAV_CONTROLES,     "Controles", "Controls")
TX(T_NAV_IDIOMA,        "Idioma", "Language")
TX(T_NAV_HERRAMIENTAS,  "Herramientas", "Tools")
TX(T_NAV_DEV,           "Avanzado / arreglos", "Advanced / fixes")
TX(T_NAV_RENDIMIENTO,  "Rendimiento", "Performance")
TX(T_NAV_SOMBRAS,      "Sombras e iluminación", "Shadows & lighting")
TX(T_NAV_DIAGNOSTICO,  "Diagnóstico", "Diagnostics")
TX(T_DEFAULT_VALUE,    "Por defecto: %ls", "Default: %ls")
TX(T_DEFAULT_ON,       "Por defecto: encendido", "Default: on")
TX(T_DEFAULT_OFF,      "Por defecto: apagado", "Default: off")
TX(T_RESET_PAGE,       "Restaurar esta página", "Restore this page")
TX(T_RESET_ALL,        "Restaurar todo…", "Restore all…")
TX(T_PAGE_RESET,       "Valores por defecto restaurados en «%ls».", "Defaults restored on “%ls”.")
TX(T_RESET_SAVED, "Valores por defecto guardados.", "Defaults saved.")
TX(T_DEFAULT_BUILD, "La del lanzador (completo-9)", "Launcher build (completo-9)")
TX(T_PROFILE_LEVELS,   "4K panorámico 3840×2160 con FXAA  ·  Ultra 4K con MSAA 8× y FXAA  ·  5K y 8K con FXAA",
                        "4K widescreen 3840×2160 with FXAA  ·  Ultra 4K with 8× MSAA and FXAA  ·  5K and 8K with FXAA")
TX(T_FIX_TEST,         "Solo para pruebas. Cambia un arreglo cada vez para poder comparar el resultado.", "For testing only. Change one fix at a time so you can compare the results.")
TX(T_FIX_EXTRA,        "El lanzador aplica las variables de [Developer] extra al final. Esta lista refleja el INI; Windows también puede aportar variables de entorno.", "The launcher applies [Developer] extra variables last. This list reflects the INI; Windows can also supply environment variables.")
TX(T_FIX_SPACE,        "Variables extra ha alcanzado el límite de 254 bytes. Libera espacio para cambiar este interruptor.", "Extra variables has reached its 254-byte limit. Free some space to change this switch.")
TX(T_LAUNCH_FAIL,      "No se pudo abrir «%ls» (error %Id).", "Could not open “%ls” (error %Id).")

TX(T_FIX_APU_PANIC, "Evita el bloqueo de la APU al entregar notificaciones.", "Avoids an APU stall when notifications are delivered.")
TX(T_FIX_CAPTURA_PAUSA, "Detiene el reloj del juego mientras se captura un fotograma.", "Holds the game clock during a frame capture.")
TX(T_FIX_CRASH_DIAG, "Añade datos sobre módulos e hilos a los informes de fallos.", "Adds module and thread details to crash reports.")
TX(T_FIX_CUBE_REFLECT, "Usa mapas cúbicos para reflejos compatibles.", "Uses cube maps for supported reflections.")
TX(T_FIX_CUBE_REFLECT2, "Corrige combinaciones de etapas en materiales con reflejos cúbicos.", "Fixes texture-stage combinations in cube-reflection materials.")
TX(T_FIX_FF_FOGGEN, "Calcula la niebla de función fija según el modo y las coordenadas del vértice.", "Computes fixed-function fog from the selected mode and vertex coordinates.")
TX(T_FIX_FF_GPU, "Activa la ruta experimental de vértices de función fija en la GPU.", "Enables the experimental fixed-function vertex path on the GPU.")
TX(T_FIX_FF_LIGHT2, "Activa el cálculo de iluminación de función fija por vértice.", "Enables per-vertex fixed-function lighting.")
TX(T_FIX_FPSCLAMP, "Permite cambiar el límite interno de simulación si se define RECOMP_FPSCLAMP (60–1000).", "Allows the internal simulation clamp to change when RECOMP_FPSCLAMP is set (60–1000).")
TX(T_FIX_GPU_CONTIG_FIRST, "Da prioridad a la ventana contigua para direcciones asignadas a esa memoria.", "Prioritizes the contiguous window for addresses mapped to that memory.")
TX(T_FIX_GPU_DIAG_TIMERS, "Condiciona los temporizadores de diagnóstico de GPU al modo de medida.", "Gates GPU diagnostic timers on measurement mode.")
TX(T_FIX_GPU_SURFACE_BOUNDS, "Comprueba los límites de memoria de las superficies de GPU.", "Checks GPU surface memory bounds.")
TX(T_FIX_GPU_WAIT, "Espera a la GPU en puntos de sincronización del juego.", "Waits for the GPU at game synchronization points.")
TX(T_FIX_LAST_SAMPLE, "Conserva la última muestra de una voz al cerrar su bloque.", "Preserves a voice’s last sample at the end of its block.")
TX(T_FIX_MAXSHADOWS, "Permite ampliar el número de personajes con sombra si se define RECOMP_MAXSHADOWS (2–16).", "Allows more characters to cast shadows when RECOMP_MAXSHADOWS is set (2–16).")
TX(T_FIX_MKB_LR, "Distingue los modificadores izquierdo y derecho del teclado.", "Distinguishes left and right keyboard modifiers.")
TX(T_FIX_PANORAMICA, "Permite ampliar la vista de la cámara 3D al usar un formato panorámico.", "Allows the 3D camera view to widen in a widescreen aspect ratio.")
TX(T_FIX_PB_BOUNDS, "Limita las lecturas de la cola de comandos NV2A a RAM válida.", "Keeps NV2A command-buffer reads within valid RAM.")
TX(T_FIX_PB_HOTSPIN, "Activa la espera breve de la cola de comandos cuando se configura su duración.", "Enables the command-buffer spin wait when a duration is configured.")
TX(T_FIX_PB_INVENTORY_GATE, "Limita el inventario diagnóstico de comandos a sesiones de medida o traza.", "Gates the diagnostic command inventory on measurement or tracing.")
TX(T_FIX_PB_WRAP, "Detecta el salto que vuelve al inicio de la cola circular de comandos.", "Detects the jump back to the start of the circular command buffer.")
TX(T_FIX_QUIET_REPORT, "Suprime el informe NV2A periódico en sesiones normales.", "Suppresses periodic NV2A reporting in normal sessions.")
TX(T_FIX_READ_BOUNCE, "Reintenta determinadas lecturas fallidas usando un búfer temporal.", "Retries certain failed reads with a temporary buffer.")
TX(T_FIX_RELAUNCH_HANDOFF, "Mantiene la ventana anterior hasta que dibuja el proceso relanzado.", "Keeps the previous window until the relaunched process draws.")
TX(T_FIX_SHADOW_PCF, "Filtra los resultados de la comparación de profundidad para las sombras.", "Filters depth-comparison results for the shadow map.")
TX(T_FIX_SHADOW_SOFT, "Suaviza el borde de las sombras con un filtro 3×3 cuando se usa PCF.", "Softens shadow edges with a 3×3 filter when PCF is in use.")
TX(T_FIX_STREAM_STALE, "Evita reutilizar datos antiguos en voces en streaming.", "Avoids reusing stale data in streamed voices.")
TX(T_FIX_SW_METHODS, "Actualiza los registros de la NV2A para métodos de software que usa el juego.", "Updates NV2A registers for software methods used by the game.")
TX(T_FIX_T16_PRESENT_DIAG, "Detalla el estado de presentación al inspeccionar una captura.", "Details presentation state when inspecting a capture.")
TX(T_FIX_T16_SWAMP_DIAG, "Registra niebla, recortes y geometría al inspeccionar el pantano.", "Logs fog, cutouts and geometry during swamp inspection.")
TX(T_FIX_T16_WATER_DIAG, "Registra los shaders de los dibujos candidatos a agua al inspeccionar.", "Logs shaders from candidate water draws during inspection.")
TX(T_FIX_TEX_LOD, "Aplica el nivel y sesgo de mipmap indicado por la NV2A.", "Applies the NV2A mip level and bias.")
TX(T_FIX_TEXGEN, "Genera coordenadas de textura a partir de posición o normales.", "Generates texture coordinates from position or normals.")
TX(T_FIX_TEXSUM_FULL, "Comprueba por completo las texturas lineales pequeñas para detectar cambios como los del texto inicial.", "Checks small linear textures in full to detect changes such as those in the opening crawl.")
TX(T_FIX_UNHANDLED_GATE, "Limita el registro de métodos pendientes a sesiones de diagnóstico.", "Gates logging of unhandled methods on diagnostic sessions.")
TX(T_FIX_VERTEX_FETCH_PLAN, "Agrupa las lecturas de memoria de los atributos de vértice.", "Groups memory reads for vertex attributes.")
TX(T_FIX_VOLUME_TEX, "Muestrea texturas volumétricas como texturas 3D en modos compatibles.", "Samples volume textures as 3D textures in supported modes.")
TX(T_FIX_WALK_CLASSIFY, "Clasifica los comandos NV2A con una tabla precalculada.", "Classifies NV2A commands with a precomputed table.")
TX(T_FIX_WALK_FF_DIRTY, "Marca los cambios de estado de función fija mediante una tabla.", "Tracks fixed-function state changes with a lookup table.")
TX(T_FIX_WALK_INDEX, "Procesa índices de vértice con una ruta directa al recorrer comandos.", "Uses a direct path for vertex indices when walking commands.")
TX(T_FIX_ZBIAS_FLOAT, "Decodifica el sesgo de profundidad como número de coma flotante.", "Decodes depth bias as a floating-point value.")
TX(T_FIX_ZBIAS_SLOPE, "Aplica el sesgo de profundidad que depende de la pendiente.", "Applies slope-dependent depth bias.")
TX(T_FIX_ZBIAS_UNITS, "Convierte el sesgo de profundidad a las unidades del formato de profundidad.", "Converts depth bias to the units of the depth format.")
TX(T_FIX_ZONLY_CLEAR, "Conserva el color al limpiar solo la profundidad.", "Preserves color during a depth-only clear.")
TX(T_NAV_CREDITOS,      "Créditos y licencias", "Credits and licences")
TX(T_GUARDAR,           "Guardar", "Save")
TX(T_DESCARTAR,         "Descartar cambios", "Discard changes")
TX(T_CERRAR,            "Cerrar", "Close")
TX(T_SIN_CAMBIOS,       "Sin cambios por guardar.", "No unsaved changes.")
TX(T_HAY_CAMBIOS,       "Hay cambios sin guardar (Ctrl+S guarda).", "There are unsaved changes (Ctrl+S saves).")
TX(T_LEIDOS,            "Ajustes leídos.", "Settings loaded.")
TX(T_DESCARTADOS,       "Cambios descartados.", "Changes discarded.")
TX(T_GUARDADO,          "Guardado en %ls.", "Saved to %ls.")
TX(T_GUARDADO_LOCAL,    "Windows no dejó escribir en %ls (error %lu; puede ser el Acceso controlado a carpetas). Guardado en %ls, que el lanzador también lee.",
                        "Windows did not allow writing to %ls (error %lu; it may be Controlled folder access). Saved to %ls, which the launcher also reads.")
TX(T_NO_GUARDADO,       "No pude guardar los ajustes (error %lu).", "Could not save the settings (error %lu).")
TX(T_PREG_SALIR,        "Hay cambios sin guardar. ¿Guardarlos antes de cerrar?", "There are unsaved changes. Save them before closing?")
TX(T_RECOMENDADO,       "Recomendado: ", "Recommended: ")
TX(T_RECOMENDADO_SUF,   " (recomendado)", " (recommended)")
TX(T_VACIO_DEFECTO,     "vacío (lo de siempre)", "empty (the usual)")
TX(T_ELEGIR_CARPETA,    "Elegir…", "Browse…")
TX(T_VALOR_NO_VALE,     "«%ls» no vale aquí (%ls). Al salir del campo vuelve el valor anterior.", "“%ls” is not valid here (%ls). Leaving the field restores the previous value.")
TX(T_RANGO,             "de %ls a %ls", "from %ls to %ls")
TX(T_TEXTO_MAL,         "texto no válido", "invalid text")
TX(T_NINGUNA,           "(ninguna)", "(none)")
TX(T_TECLA_REPETIDA,    "Ojo: esta tecla también está en «%ls».", "Note: this key is also used for “%ls”.")
TX(T_SI,                "sí", "yes")
TX(T_NO,                "no", "no")
TX(T_ERROR,             "Error", "Error")
TX(T_AVISO,             "Aviso", "Warning")
TX(T_OCUPADO,           "Ya hay una tarea en marcha: espera a que termine.", "A task is already running: wait for it to finish.")
TX(T_TAREA_EN_MARCHA,   "Hay una tarea en marcha. ¿Cerrar de todos modos? (se cancela)", "A task is running. Close anyway? (it will be cancelled)")
TX(T_CANCELADO,         "Cancelado.", "Cancelled.")
TX(T_JUEGO_ABIERTO_AVISO,"El juego está abierto: los cambios se notarán la próxima vez que lo abras.", "The game is running: changes apply the next time you start it.")

/* ---- Jugar ---- */
TX(T_JUGAR,             "Jugar", "Play")
TX(T_JUGAR_MEDIR,       "Jugar y medir", "Play and measure")
#ifdef OBIWAN_FUSION
TX(T_JUGAR_AYUDA, "Jugar guarda tus ajustes e inicia el juego en esta ventana. Jugar y medir guarda un registro de rendimiento.", "Play saves your settings and starts the game in this window. Play and measure saves a performance log.")
#else
TX(T_JUGAR_AYUDA, "El botón Jugar guarda los ajustes y abre «Jugar Obi-Wan.exe». Jugar y medir usa el script del lanzador y abre la carpeta con los resultados al terminar.", "The Play button saves your settings and opens “Jugar Obi-Wan.exe”. Play and measure uses the launcher script and opens the results folder when it finishes.")
#endif
TX(T_LISTO,             "Listo para jugar", "Ready to play")
TX(T_NO_LISTO,          "Falta algo para jugar: mira lo que sale en rojo", "Something is missing: look at the red lines")
TX(T_ESTADO_JUEGO,      "Estado del juego", "Game status")
TX(T_LANZADOR,          "Lanzador", "Launcher")
TX(T_COMPILADO,         "Juego compilado", "Built game")
TX(T_EDICION,           "Edición", "Edition")
TX(T_CARPETA_JUEGO,     "Carpeta del juego", "Game folder")
TX(T_FIRMA,             "Firma del default.xbe", "default.xbe signature")
TX(T_ARCHIVOS,          "Archivos del juego", "Game files")
TX(T_PARTIDAS,          "Partidas", "Saves")
TX(T_AJUSTES,           "Ajustes", "Settings")
TX(T_ABIERTO,           "Juego abierto ahora", "Game running now")
TX(T_ENCONTRADO,        "%ls (encontrado)", "%ls (found)")
TX(T_FALTA,             "%ls (falta)", "%ls (missing)")
TX(T_COMPILADO_V,       "%ls · %.1f MB · %ls", "%ls · %.1f MB · %ls")
TX(T_FIRMA_OK,          "%ls (firma correcta)", "%ls (signature matches)")
TX(T_FIRMA_DESCONOCIDA, "desconocida: no es de ninguna edición conocida", "unknown: it matches no known edition")
TX(T_FIRMA_PAL,         "%ls: falta compilar la edición PAL", "%ls: the PAL edition is not built yet")
TX(T_FIRMA_NO_XBE,      "no hay default.xbe", "there is no default.xbe")
TX(T_SIN_CARPETA,       "no hay carpeta del juego (usa Idioma > Importar ISO)", "no game folder (use Language > Import ISO)")
TX(T_ARCH_OK, "%d archivos con el tamaño correcto (comprobación completa en Diagnóstico)", "%d files with the right size (full check in Diagnostics)")
TX(T_ARCH_MAL, "%d de %d archivos cambiados o que faltan. Usa Diagnóstico > Verificar.", "%d of %d files changed or missing. Use Diagnostics > Verify.")
TX(T_ARCH_SIN,          "sin EXTRACCION.json: no puedo comprobar los archivos", "no EXTRACCION.json: the files cannot be checked")
TX(T_PART_N,            "%d archivos en %ls", "%d files in %ls")
TX(T_PART_VACIA,        "todavía no hay partidas (%ls)", "no saves yet (%ls)")
TX(T_INI_NO, "Sin obiwan.ini. Se aplican los valores por defecto.", "No obiwan.ini. Defaults apply.")
TX(T_INI_N,             "%d ajustes distintos del de por defecto (%ls)", "%d settings differ from the default (%ls)")
TX(T_INI_DEFECTO,       "todo por defecto (%ls)", "all defaults (%ls)")
TX(T_INI_AVISOS,        "obiwan.ini tiene %d avisos (valores que no valen): se usan los de por defecto", "obiwan.ini has %d warnings (invalid values): the defaults are used")
TX(T_ABIERTO_SI,        "sí: ciérralo antes de medir o importar", "yes: close it before measuring or importing")
TX(T_ULTIMA,            "Última partida", "Last game")
TX(T_ULT_NINGUNA, "Todavía no hay registros de partidas.", "No game logs yet.")
TX(T_ULT_FECHA,         "Fecha", "Date")
TX(T_ULT_RESULTADO,     "Resultado", "Result")
TX(T_ULT_BIEN,          "cerró bien (código 0)", "closed fine (code 0)")
TX(T_ULT_ERROR,         "terminó con error (código %lu)", "ended with an error (code %lu)")
TX(T_ULT_SIN,           "sin línea de cierre: sigue abierto o se cortó", "no closing line: still running or cut off")
TX(T_ULT_FPS,           "Imágenes por segundo (media)", "Frames per second (average)")
TX(T_ULT_FPS_V,         "%.1f (media de %d medidas cada pocos segundos)", "%.1f (average of %d readings a few seconds apart)")
TX(T_SIN_DATOS,         "sin datos", "no data")
TX(T_ULT_TIRONES,       "Tirones", "Stutters")
TX(T_ULT_TIRONES_V,     "%lu imágenes de más de 33 ms (%lu de más de 50 ms) de %lu", "%lu frames over 33 ms (%lu over 50 ms) out of %lu")
TX(T_ULT_TIRONES_NO,    "sin datos: usa Jugar y medir", "no data: use Play and measure")
TX(T_ULT_MODO,          "Modo", "Mode")
TX(T_ABRIR_LOG,         "Abrir log", "Open log")
TX(T_ABRIR_LOGS,        "Abrir carpeta de logs", "Open logs folder")
TX(T_COMPROBAR,         "Comprobar de nuevo", "Check again")
TX(T_JUEGO_YA_ABIERTO,  "El juego ya está abierto.", "The game is already running.")
TX(T_GAME_EXIT_OK, "Has vuelto al configurador.", "Back to settings.")
TX(T_GAME_EXIT_ERROR, "El juego se cerró con un error. Puedes consultar el registro en Diagnóstico.",
                      "The game stopped with an error. See the log under Diagnostics.")
TX(T_NO_ENCUENTRO,      "No encuentro «%ls».", "Cannot find “%ls”.")
TX(T_ABIERTO_OK,        "Abierto «%ls».", "Opened “%ls”.")

/* ---- Pantalla ---- */
TX(T_NOTA_PANTALLA,     "No existe pantalla completa exclusiva en este port: «Pantalla completa sin bordes» cubre todo el monitor y es lo más parecido. En el juego, F11 o Alt+Intro cambian entre ventana y pantalla completa. Por defecto el juego marca su propio ritmo, como hasta ahora.",
                        "This port has no exclusive fullscreen: “Borderless fullscreen” covers the whole monitor and is the closest thing. In game, F11 or Alt+Enter switch between window and fullscreen. By default the game keeps its own pacing, as until now.")
TX(T_MONITORES,         "Monitores que ve Windows: %ls", "Monitors Windows sees: %ls")
TX(T_PRINCIPAL,         "principal", "main")

/* ---- Gráficos ---- */
TX(T_NOTA_ULTRA,        "Texturas Ultra: no salen porque no existe un pack de texturas para Obi-Wan (el código de texturas Ultra viene de otro juego y su pack es de ese juego).",
                        "Ultra textures: not shown because no texture pack exists for Obi-Wan (the Ultra texture code comes from another game and its pack belongs to that game).")
TX(T_NOTA_ARREGLOS,     "Los arreglos gráficos (TEX_LOD, SHADOW_PCF…) van encendidos y solo se pueden apagar en Desarrollador, para comparar.",
                        "The graphics fixes (TEX_LOD, SHADOW_PCF…) are on and can only be turned off in Developer, to compare.")
TX(T_SEC_CALIDAD,       "Calidad de imagen", "Image quality")
TX(T_SEC_IMAGEN, "Ajustes de imagen y HDR", "Picture and HDR settings")
TX(T_SEC_AVANZADO,      "Avanzado", "Advanced")

/* ---- Audio ---- */
TX(T_PROBAR_SONIDO,     "Probar sonido", "Test sound")
TX(T_PROBAR_SONIDO_AYUDA,"Toca un tono corto en la salida y con el volumen elegidos (aunque no estén guardados). No usa el juego.",
                        "Plays a short tone on the chosen output at the chosen volume (even if not saved). It does not use the game.")
TX(T_PREDETERMINADA,    "Predeterminada de Windows", "Windows default")
TX(T_NO_CONECTADA,      "%ls (no conectada)", "%ls (not connected)")
TX(T_SONIDO_OK,         "Sonó en: %ls, al %d %%.", "Played on: %ls, at %d %%.")
TX(T_SONIDO_MAL,        "No pude tocar el tono (error 0x%08lX).", "Could not play the tone (error 0x%08lX).")
TX(T_SONIDO_SONANDO,    "Sonando…", "Playing…")
TX(T_NOTA_VOLUMENES,    "Volumen de música, voces y efectos por separado: no se puede. El juego los mezcla en su chip de sonido (emulado) antes de que lleguen al PC.",
                        "Separate music, voice and effects volume: not possible. The game mixes them in its (emulated) sound chip before they reach the PC.")

/* ---- Controles ---- */
TX(T_SEC_MANDO,         "Mando", "Controller")
TX(T_SEC_RATON,         "Ratón", "Mouse")
TX(T_SEC_TECLAS,        "Teclas", "Keys")
TX(T_PROBAR_MANDO,      "Probar mando", "Test controller")
TX(T_PARAR_MANDO,       "Parar la prueba", "Stop the test")
TX(T_PROBAR_MANDO_AYUDA,"Solo lee el mando: no vibra ni cambia nada. Solo con el juego cerrado.", "Only reads the controller: no rumble, nothing changes. Only with the game closed.")
TX(T_MANDO_NINGUNO,     "No veo ningún mando conectado.", "No controller connected.")
TX(T_MANDO_JUEGO,       "Cierra el juego para probar el mando.", "Close the game to test the controller.")
TX(T_MANDO_XINPUT,      "Mando %d: stick izq. %+6d %+6d · stick der. %+6d %+6d · gatillos %3d %3d · botones: %ls",
                        "Pad %d: left stick %+6d %+6d · right stick %+6d %+6d · triggers %3d %3d · buttons: %ls")
TX(T_MANDO_JOY,         "Mando no XInput %d: X %5lu Y %5lu Z %5lu R %5lu · botones %08lX", "Non-XInput pad %d: X %5lu Y %5lu Z %5lu R %5lu · buttons %08lX")
TX(T_MKB_INI,           "Hay un mkb.ini en %ls. El juego lo lee después de estos ajustes y le gana: lo que cambies aquí del teclado y el ratón puede no notarse. Bórralo o cámbiale el nombre para usar esta página.",
                        "There is an mkb.ini in %ls. The game reads it after these settings and it wins: what you change here for keyboard and mouse may not apply. Delete or rename it to use this page.")
TX(T_NOTA_TECLAS,       "F9, F11 y F12 están reservadas. Los botones del ratón son fijos: izquierdo = gatillo derecho, derecho = gatillo izquierdo, central o rueda = Y, laterales = blanco y negro.",
                        "F9, F11 and F12 are reserved. Mouse buttons are fixed: left = right trigger, right = left trigger, middle or wheel = Y, side buttons = white and black.")

/* ---- Idioma ---- */
TX(T_SEC_EDICIONES,     "Ediciones del juego", "Game editions")
TX(T_NOTA_EDICIONES, "El lanzador reconoce la edición por la firma de default.xbe. Las ediciones PAL se pueden guardar como preferencia, pero solo está compilada la de EE. UU.", "The launcher identifies the edition from the default.xbe signature. You can save a PAL edition as your preference. The USA edition is the one with a build.")
TX(T_COL_IDIOMA,        "Idioma", "Language")
TX(T_COL_FIRMA,         "Firma", "Signature")
TX(T_COL_ESTADO,        "Estado", "Status")
TX(T_COL_CARPETA,       "Archivos", "Files")
TX(T_ED_LISTA,          "Lista para jugar", "Ready to play")
TX(T_ED_FALTA,          "Falta compilar la edición PAL", "The PAL edition is not built yet")
TX(T_ED_CARPETA_SI,     "importada (%ls)", "imported (%ls)")
TX(T_ED_CARPETA_NO,     "no importada", "not imported")
TX(T_IMPORTAR,          "Importar ISO…", "Import ISO…")
TX(T_IMPORTAR_AYUDA,    "Copia los archivos de tu propia ISO a private\\game\\<edición>. La ISO solo se lee. La edición se reconoce por la firma del default.xbe; una ISO desconocida se rechaza, y nunca se sobrescribe una carpeta que ya tenga archivos.",
                        "Copies the files of your own ISO to private\\game\\<edition>. The ISO is only read. The edition is recognised by the default.xbe signature; an unknown ISO is refused, and a folder that already has files is never overwritten.")
TX(T_IMP_LEYENDO,       "Leyendo la ISO…", "Reading the ISO…")
TX(T_IMP_COPIANDO,      "Copiando %d de %d (%ls)…", "Copying %d of %d (%ls)…")
TX(T_IMP_VERIFICANDO,   "Comprobando lo copiado…", "Checking the copy…")
TX(T_IMP_OK,            "Importada la edición %ls: %d archivos en %ls.", "Imported the %ls edition: %d files in %ls.")
TX(T_IMP_ERR,           "No se importó: %ls", "Not imported: %ls")
TX(T_E_ABRIR,           "no puedo abrir la ISO", "cannot open the ISO")
TX(T_E_NO_XDVDFS,       "no es una imagen de disco de Xbox (no hay sistema de archivos XDVDFS)", "not an Xbox disc image (no XDVDFS file system)")
TX(T_E_SIN_XBE,         "la ISO no tiene default.xbe", "the ISO has no default.xbe")
TX(T_E_DESCONOCIDA,     "la firma del default.xbe no es de ninguna edición conocida de Obi-Wan", "the default.xbe signature matches no known edition of Obi-Wan")
TX(T_E_YA_IMPORTADA,    "esa edición ya está importada en %ls (tiene EXTRACCION.json)", "that edition is already imported in %ls (it has EXTRACCION.json)")
TX(T_E_DESTINO,         "la carpeta de destino ya tiene archivos (%ls): no sobrescribo nada", "the destination folder already has files (%ls): nothing is overwritten")
TX(T_E_TEMPORAL,        "quedó una importación a medias en %ls: bórrala o muévela antes de repetir", "a half-done import is left in %ls: delete or move it before retrying")
TX(T_E_ESPACIO,         "no hay sitio: hacen falta %.1f GB y hay %.1f GB libres", "not enough space: %.1f GB needed, %.1f GB free")
TX(T_E_LECTURA,         "error leyendo la ISO", "error reading the ISO")
TX(T_E_ESCRITURA,       "error escribiendo %ls (error %lu)", "error writing %ls (error %lu)")
TX(T_E_ISO_CAMBIO,      "la ISO cambió mientras la leía", "the ISO changed while it was being read")
TX(T_E_ESTRUCTURA,      "la ISO tiene una estructura rara (%ls)", "the ISO has an odd structure (%ls)")
TX(T_E_VERIF,           "lo copiado no coincide con la ISO", "the copy does not match the ISO")
TX(T_FILTRO_ISO,        "Imagen de disco (*.iso)", "Disc image (*.iso)")
TX(T_FILTRO_ZIP,        "Archivo zip (*.zip)", "Zip file (*.zip)")

/* ---- Herramientas ---- */
TX(T_SEC_CARPETAS,      "Carpetas", "Folders")
TX(T_ABRIR_PARTIDAS,    "Abrir carpeta de partidas", "Open saves folder")
TX(T_ABRIR_JUEGO,       "Abrir carpeta del juego", "Open game folder")
TX(T_SEC_COPIAS,        "Copias de las partidas", "Save backups")
TX(T_COPIAR,            "Hacer copia ahora", "Back up now")
TX(T_RESTAURAR,         "Restaurar la copia elegida", "Restore the chosen backup")
TX(T_COPIAS_AYUDA,      "Las copias van a %ls, con la fecha. Restaurar primero hace otra copia de lo que hay: nunca se borra nada.",
                        "Backups go to %ls, dated. Restoring first backs up what is there: nothing is ever deleted.")
TX(T_COPIA_OK,          "Copia hecha: %ls (%d archivos).", "Backup done: %ls (%d files).")
TX(T_COPIA_ERR,         "No pude hacer la copia (error %lu).", "Could not make the backup (error %lu).")
TX(T_COPIA_NADA,        "No hay partidas que copiar.", "There are no saves to back up.")
TX(T_SIN_COPIAS,        "(no hay copias)", "(no backups)")
TX(T_PREG_RESTAURAR,    "¿Restaurar la copia «%ls»? Antes se copian las partidas actuales.", "Restore the backup “%ls”? The current saves are backed up first.")
TX(T_RESTAURADO,        "Restaurada «%ls». Las partidas que había están en «%ls».", "Restored “%ls”. The previous saves are in “%ls”.")
TX(T_SEC_MEDIR,         "Medir", "Measure")
TX(T_MEDIR_TODO,        "Medir todo", "Measure everything")
TX(T_MEDIR_AYUDA, "El script «MEDIR TODO - Obi-Wan 11.bat» arranca el juego con medidas y reúne los registros, las capturas y el audio guardado al terminar.", "The “MEDIR TODO - Obi-Wan 11.bat” script starts the game with measurements and collects logs, captures and saved audio when it finishes.")
TX(T_SEC_DIAG,          "Diagnóstico", "Diagnostics")
TX(T_EXPORTAR_DIAG,     "Exportar diagnóstico (.zip)…", "Export diagnostics (.zip)…")
TX(T_DIAG_AYUDA,        "Junta el estado del juego, obiwan.ini y los 3 últimos logs en un zip para pedir ayuda. Quita tu nombre de usuario y el nombre del equipo.",
                        "Puts the game status, obiwan.ini and the last 3 logs in a zip to ask for help. Your user name and computer name are removed.")
TX(T_DIAG_OK,           "Diagnóstico guardado en %ls (%d archivos).", "Diagnostics saved to %ls (%d files).")
TX(T_DIAG_ERR,          "No pude escribir el zip (error %lu).", "Could not write the zip (error %lu).")
TX(T_SEC_VERIF,         "Archivos del juego", "Game files")
TX(T_VERIFICAR,         "Verificar archivos del juego", "Verify game files")
TX(T_VERIF_AYUDA,       "Calcula la firma de cada archivo y la compara con EXTRACCION.json. Tarda unos minutos y no cambia nada.",
                        "Computes the signature of every file and compares it with EXTRACCION.json. It takes a few minutes and changes nothing.")
TX(T_VERIF_OK,          "Todo bien: %d archivos comprobados.", "All good: %d files checked.")
TX(T_VERIF_MAL,         "%d cambiados, %d que faltan y %d de más (lista en %ls).", "%d changed, %d missing and %d extra (list in %ls).")
TX(T_VERIF_PROGRESO,    "Comprobando %d de %d…", "Checking %d of %d…")
TX(T_VERIF_SIN,         "No hay EXTRACCION.json en la carpeta del juego: no hay con qué comparar.", "There is no EXTRACCION.json in the game folder: nothing to compare with.")
TX(T_BORRAR_CACHE,      "Borrar caché de shaders", "Delete shader cache")
TX(T_CACHE_AYUDA,       "Manda la carpeta shadercache a la papelera (se puede recuperar). El juego la rehace; el primer arranque va algo más a tirones.",
                        "Sends the shadercache folder to the recycle bin (it can be recovered). The game rebuilds it; the first start stutters a bit more.")
TX(T_CACHE_OK,          "Caché de shaders enviada a la papelera.", "Shader cache sent to the recycle bin.")
TX(T_CACHE_NO,          "No hay caché de shaders.", "There is no shader cache.")
TX(T_CACHE_ERR,         "No pude mover la caché a la papelera (error %d).", "Could not move the cache to the recycle bin (error %d).")
TX(T_SEC_PERFILES,      "Perfiles", "Profiles")
TX(T_PERFIL_NOMBRE,     "Nombre del perfil", "Profile name")
TX(T_GUARDAR_PERFIL,    "Guardar como perfil", "Save as profile")
TX(T_CARGAR_PERFIL,     "Cargar perfil", "Load profile")
TX(T_PERFIL_NO_CARGADO, "No se pudo leer el perfil «%ls». Tus ajustes siguen activos.", "Could not read the profile “%ls”. Your current settings are still active.")
#ifdef OBIWAN_FUSION
TX(T_PERFIL_AYUDA, "Guarda un perfil para conservar estos ajustes. Carga el perfil que quieras usar antes de jugar.", "Save a profile to keep these settings. Load the profile you want before playing.")
#else
TX(T_PERFIL_AYUDA, "Un perfil es una copia de estos ajustes en perfiles\\<nombre>.ini. «Jugar Obi-Wan.exe --perfil <nombre>» juega con él.", "A profile is a copy of these settings in perfiles\\<name>.ini. “Jugar Obi-Wan.exe --perfil <name>” plays with it.")
#endif
TX(T_PERFIL_OK,         "Perfil guardado en %ls.", "Profile saved to %ls.")
TX(T_PERFIL_CARGADO,    "Perfil «%ls» cargado: pulsa Guardar para usarlo al jugar.", "Profile “%ls” loaded: press Save to use it when playing.")
TX(T_PERFIL_MAL,        "Nombre no válido: solo letras, números, punto, guion y guion bajo.", "Invalid name: only letters, digits, dot, dash and underscore.")
TX(T_SIN_PERFILES,      "(no hay perfiles)", "(no profiles)")
TX(T_RESTABLECER,       "Restablecer todo", "Reset everything")
TX(T_PREG_RESTABLECER,  "¿Volver todos los ajustes a los de por defecto? Antes se guarda una copia del obiwan.ini actual (obiwan.ini.bak-<fecha>).", "Return every setting to its default? A copy of the current obiwan.ini is kept first (obiwan.ini.bak-<date>).")
TX(T_RESTABLECIDO,      "Ajustes por defecto guardados. El anterior está en %ls.", "Defaults saved. The previous file is in %ls.")
TX(T_SEC_MANTENIMIENTO, "Mantenimiento", "Maintenance")
TX(T_CIERRA_JUEGO,      "Cierra el juego antes de hacer esto.", "Close the game before doing this.")

/* ---- Desarrollador ---- */
TX(T_DEV_AVISO,         "Estos interruptores son para medir y comparar. Pueden hacer que el juego vaya peor o no arranque. ¿Activar el modo desarrollador?",
                        "These switches are for measuring and comparing. They can make the game run worse or not start. Turn developer mode on?")
TX(T_DEV_INACTIVO, "Activa el modo desarrollador en Avanzado / arreglos para aplicar los ajustes de prueba.", "Turn on Developer mode in Advanced / fixes to apply test settings.")
TX(T_SEC_ARREGLOS, "Interruptores de prueba", "Test switches")
TX(T_SEC_MEDIDAS,       "Medidas (apagadas por defecto)", "Measurements (off by default)")
TX(T_SEC_OTROS,         "Otros", "Other")
TX(T_VER_ENTORNO,       "Ver qué pondría el lanzador", "Show what the launcher would set")
TX(T_VER_ENTORNO_AYUDA, "El modo en seco muestra las variables y la orden que usaría con los ajustes actuales.", "Dry run shows the variables and command it would use with the current settings.")

/* ---- Créditos ---- */
TX(T_CREDITOS_TEXTO,    "Port de PC de Star Wars: Obi-Wan (Xbox, 2001) por recompilación estática del ejecutable original. Necesitas tu propia copia del juego: aquí no hay datos del juego.\r\n\r\n"
                        "Piezas y licencias (el texto completo de cada una está debajo):\r\n"
                        "· obiwan-recomp, el proyecto del port: GPL-3.0.\r\n"
                        "· xboxrecomp (runtime: kernel, vídeo, audio y entrada): MIT.\r\n"
                        "· Partes del render tomadas de Two Towers Recompiled (gpu_tt): MIT, con sus créditos en cada archivo.\r\n"
                        "· Partes de xemu (sonido MCPX APU y registros NV2A): LGPL-2.1 o posterior. Autores en NOTICE: espes, Jannik Vogel y Matt Borgerson.\r\n"
                        "· SDL2 (mandos): licencia zlib.\r\n"
                        "· obiwan.ini, el lanzador y este configurador: parte de este port (Claude, 2026).",
                        "PC port of Star Wars: Obi-Wan (Xbox, 2001) by static recompilation of the original executable. You need your own copy of the game: no game data is included.\r\n\r\n"
                        "Parts and licences (each full text is below):\r\n"
                        "· obiwan-recomp, the port project: GPL-3.0.\r\n"
                        "· xboxrecomp (runtime: kernel, video, audio and input): MIT.\r\n"
                        "· Render parts taken from Two Towers Recompiled (gpu_tt): MIT, credited in each file.\r\n"
                        "· Parts of xemu (MCPX APU sound and NV2A registers): LGPL-2.1 or later. Authors in NOTICE: espes, Jannik Vogel and Matt Borgerson.\r\n"
                        "· SDL2 (controllers): zlib licence.\r\n"
                        "· obiwan.ini, the launcher and this configurator: part of this port (Claude, 2026).")
TX(T_MARCAS,            "Star Wars, Obi-Wan y los nombres relacionados son marcas de sus dueños (Lucasfilm Ltd.). Este port no está hecho, afiliado ni respaldado por ellos.",
                        "Star Wars, Obi-Wan and related names are trademarks of their owners (Lucasfilm Ltd.). This port is not made, affiliated with or endorsed by them.")
TX(T_LICENCIA,          "Licencia", "Licence")
#endif
