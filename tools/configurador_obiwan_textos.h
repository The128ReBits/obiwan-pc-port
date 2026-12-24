/* configurador_obiwan_textos.h -- textos de la ventana de "Configurar Obi-Wan.exe"
 * (Claude completo-4, 2026-11-06). UTF-8, compilar con /utf-8.
 *
 * Una fila por texto: TX(identificador, "español", "English", "français", "Deutsch", "italiano").
 * Para añadir un idioma:
 *   1. añade una columna más a TODAS las filas de abajo (mismo orden que TX_IDIOMAS),
 *   2. añade su código a TX_IDIOMAS,
 *   3. añade el código a la lista de [Language] interfaz en tools/obiwan_ajustes.h
 *      y su nombre en las dos columnas de opciones; amplía aj_defecto si
 *      el idioma se debe seleccionar automáticamente en Windows.
 * AjDef en tools/obiwan_ajustes.h solo tiene campos es/en para el nombre,
 * la ayuda y las opciones de cada ajuste. Para los demás idiomas se usa el inglés.
 * Los %ls, %d, %lu... son huecos que rellena el programa: mantenlos en el mismo orden. */

#ifndef TX_IDIOMAS
#define TX_IDIOMAS "es", "en", "fr", "de", "it"
#endif

#ifdef TX
/* ---- ventana ---- */
TX(T_TITULO,            "Configurar Obi-Wan", "Configure Obi-Wan",
    "Configurer Obi-Wan",
    "Obi-Wan konfigurieren",
    "Configura Obi-Wan")
TX(T_SUBTITULO,         "Star Wars: Obi-Wan · port de PC hecho por aficionados", "Star Wars: Obi-Wan · fan-made PC port",
    "Star Wars: Obi-Wan · portage PC réalisé par des fans",
    "Star Wars: Obi-Wan · PC-Portierung von Fans",
    "Star Wars: Obi-Wan · porting per PC realizzato dai fan")
TX(T_NAV_JUGAR,         "Jugar", "Play",
    "Jouer",
    "Spielen",
    "Gioca")
TX(T_NAV_PANTALLA,      "Pantalla", "Display",
    "Affichage",
    "Anzeige",
    "Schermo")
TX(T_NAV_GRAFICOS,      "Gráficos", "Graphics",
    "Graphismes",
    "Grafik",
    "Grafica")
TX(T_NAV_AUDIO,         "Audio", "Audio",
    "Audio",
    "Audio",
    "Audio")
TX(T_NAV_CONTROLES,     "Controles", "Controls",
    "Commandes",
    "Steuerung",
    "Comandi")
TX(T_NAV_IDIOMA,        "Idioma", "Language",
    "Langue",
    "Sprache",
    "Lingua")
TX(T_NAV_HERRAMIENTAS,  "Herramientas", "Tools",
    "Outils",
    "Werkzeuge",
    "Strumenti")
TX(T_NAV_DEV,           "Avanzado / arreglos", "Advanced / fixes",
    "Avancé / correctifs",
    "Erweitert / Korrekturen",
    "Avanzate / correzioni")
TX(T_NAV_RENDIMIENTO,  "Rendimiento", "Performance",
    "Performances",
    "Leistung",
    "Prestazioni")
TX(T_NAV_SOMBRAS,      "Sombras e iluminación", "Shadows & lighting",
    "Ombres et éclairage",
    "Schatten und Beleuchtung",
    "Ombre e illuminazione")
TX(T_NAV_DIAGNOSTICO,  "Diagnóstico", "Diagnostics",
    "Diagnostic",
    "Diagnose",
    "Diagnostica")
TX(T_DEFAULT_VALUE,    "Por defecto: %ls", "Default: %ls",
    "Par défaut : %ls",
    "Standard: %ls",
    "Predefinito: %ls")
TX(T_DEFAULT_ON,       "Por defecto: encendido", "Default: on",
    "Par défaut : activé",
    "Standard: ein",
    "Predefinito: attivo")
TX(T_DEFAULT_OFF,      "Por defecto: apagado", "Default: off",
    "Par défaut : désactivé",
    "Standard: aus",
    "Predefinito: disattivato")
TX(T_RESET_PAGE,       "Restaurar esta página", "Restore this page",
    "Réinitialiser cette page",
    "Diese Seite zurücksetzen",
    "Ripristina questa pagina")
TX(T_RESET_ALL,        "Restaurar todo…", "Restore all…",
    "Tout réinitialiser…",
    "Alles zurücksetzen…",
    "Ripristina tutto…")
TX(T_PAGE_RESET,       "Valores por defecto restaurados en «%ls».", "Defaults restored on “%ls”.",
    "Valeurs par défaut rétablies dans « %ls ».",
    "Standardeinstellungen in „%ls“ wiederhergestellt.",
    "Ripristinate le impostazioni predefinite in «%ls».")
TX(T_RESET_SAVED, "Valores por defecto guardados.", "Defaults saved.",
    "Valeurs par défaut enregistrées.",
    "Standardeinstellungen gespeichert.",
    "Impostazioni predefinite salvate.")
TX(T_DEFAULT_BUILD, "La del lanzador (completo-9)", "Launcher build (completo-9)",
    "Version du lanceur (completo-9)",
    "Launcher-Version (completo-9)",
    "Versione dell’avviatore (completo-9)")
TX(T_PROFILE_LEVELS,   "1440p panorámico 2560×1440 con MSAA 4×  ·  4K panorámico 3840×2160 con FXAA  ·  Ultra 4K con MSAA 8× y FXAA  ·  5K y 8K con FXAA  ·  Ultimate: 4K con MSAA 4×, FXAA e iluminación nueva",
                        "1440p widescreen 2560×1440 with 4× MSAA  ·  4K widescreen 3840×2160 with FXAA  ·  Ultra 4K with 8× MSAA and FXAA  ·  5K and 8K with FXAA  ·  Ultimate: 4K with 4× MSAA, FXAA and new lighting",
    "1440p panoramique 2560×1440 avec MSAA 4×  ·  4K panoramique 3840×2160 avec FXAA  ·  Ultra 4K avec MSAA 8× et FXAA  ·  5K et 8K avec FXAA  ·  Ultimate : 4K avec MSAA 4×, FXAA et nouvel éclairage",
    "1440p-Breitbild 2560×1440 mit 4× MSAA  ·  4K-Breitbild 3840×2160 mit FXAA  ·  Ultra 4K mit 8× MSAA und FXAA  ·  5K und 8K mit FXAA  ·  Ultimate: 4K mit 4× MSAA, FXAA und neuer Beleuchtung",
    "1440p panoramico 2560×1440 con MSAA 4×  ·  4K panoramico 3840×2160 con FXAA  ·  Ultra 4K con MSAA 8× e FXAA  ·  5K e 8K con FXAA  ·  Ultimate: 4K con MSAA 4×, FXAA e nuova illuminazione")
TX(T_SEC_PARTIDA,      "Partida", "Game",
    "Partie",
    "Spiel",
    "Partita")
TX(T_FIX_TEST,         "Solo para pruebas. Cambia un arreglo cada vez para poder comparar el resultado.", "For testing only. Change one fix at a time so you can compare the results.",
    "Réservé aux essais. Modifiez un seul correctif à la fois pour comparer les résultats.",
    "Nur zum Testen. Ändere jeweils eine Korrektur, um die Ergebnisse vergleichen zu können.",
    "Solo per le prove. Modifica una correzione alla volta per confrontare i risultati.")
TX(T_FIX_EXTRA,        "El lanzador aplica las variables de [Developer] extra al final. Esta lista refleja el INI; Windows también puede aportar variables de entorno.", "The launcher applies [Developer] extra variables last. This list reflects the INI; Windows can also supply environment variables.",
    "Le lanceur applique en dernier les variables supplémentaires de [Developer]. Cette liste reflète le fichier INI. Windows peut aussi fournir des variables d’environnement.",
    "Der Launcher übernimmt die zusätzlichen Variablen aus [Developer] zuletzt. Die Liste zeigt den Inhalt der INI-Datei. Windows kann weitere Umgebungsvariablen bereitstellen.",
    "L’avviatore applica per ultime le variabili extra di [Developer]. L’elenco rispecchia il file INI. Anche Windows può fornire variabili d’ambiente.")
TX(T_FIX_SPACE,        "Variables extra ha alcanzado el límite de 254 bytes. Libera espacio para cambiar este interruptor.", "Extra variables has reached its 254-byte limit. Free some space to change this switch.",
    "Les variables supplémentaires occupent déjà 254 octets, la taille maximale. Libérez de la place pour modifier ce réglage.",
    "Die zusätzlichen Variablen haben das Limit von 254 Byte erreicht. Schaffe Platz, um diese Option zu ändern.",
    "Le variabili extra hanno raggiunto il limite di 254 byte. Libera spazio per modificare questa opzione.")
TX(T_LAUNCH_FAIL,      "No se pudo abrir «%ls» (error %Id).", "Could not open “%ls” (error %Id).",
    "Impossible d’ouvrir « %ls » (erreur %Id).",
    "„%ls“ konnte nicht geöffnet werden (Fehler %Id).",
    "Impossibile aprire «%ls» (errore %Id).")

TX(T_FIX_APU_PANIC, "Evita el bloqueo de la APU al entregar notificaciones.", "Avoids an APU stall when notifications are delivered.",
    "Évite un blocage de l’APU lors de l’envoi des notifications.",
    "Verhindert, dass die APU beim Zustellen von Benachrichtigungen hängen bleibt.",
    "Evita il blocco dell’APU durante la consegna delle notifiche.")
TX(T_FIX_CAPTURA_PAUSA, "Detiene el reloj del juego mientras se captura un fotograma.", "Holds the game clock during a frame capture.",
    "Met l’horloge du jeu en pause pendant la capture d’une image.",
    "Hält die Spieluhr während einer Bildaufnahme an.",
    "Ferma l’orologio del gioco durante la cattura di un fotogramma.")
TX(T_FIX_CRASH_DIAG, "Añade datos sobre módulos e hilos a los informes de fallos.", "Adds module and thread details to crash reports.",
    "Ajoute aux rapports de plantage des détails sur les modules et les threads.",
    "Ergänzt Absturzberichte um Angaben zu Modulen und Threads.",
    "Aggiunge ai rapporti di arresto anomalo dettagli su moduli e thread.")
TX(T_FIX_CUBE_REFLECT, "Usa mapas cúbicos para reflejos compatibles.", "Uses cube maps for supported reflections.",
    "Utilise des textures cubiques pour les reflets compatibles.",
    "Verwendet Würfeltexturen für unterstützte Reflexionen.",
    "Usa mappe cubiche per i riflessi compatibili.")
TX(T_FIX_CUBE_REFLECT2, "Corrige combinaciones de etapas en materiales con reflejos cúbicos.", "Fixes texture-stage combinations in cube-reflection materials.",
    "Corrige les combinaisons d’étages de texture des matériaux à reflets cubiques.",
    "Korrigiert Kombinationen von Texturstufen in Materialien mit Würfelreflexionen.",
    "Corregge le combinazioni degli stadi di texture nei materiali con riflessi cubici.")
TX(T_FIX_FF_FOGGEN, "Calcula la niebla de función fija según el modo y las coordenadas del vértice.", "Computes fixed-function fog from the selected mode and vertex coordinates.",
    "Calcule le brouillard à fonction fixe selon le mode et les coordonnées du sommet.",
    "Berechnet den Fixed-Function-Nebel anhand des Modus und der Vertexkoordinaten.",
    "Calcola la nebbia a funzione fissa in base alla modalità e alle coordinate del vertice.")
TX(T_FIX_FF_GPU, "Activa la ruta experimental de vértices de función fija en la GPU.", "Enables the experimental fixed-function vertex path on the GPU.",
    "Active le traitement expérimental des sommets à fonction fixe sur le GPU.",
    "Aktiviert die experimentelle Verarbeitung von Fixed-Function-Vertices auf der GPU.",
    "Attiva il percorso sperimentale dei vertici a funzione fissa sulla GPU.")
TX(T_FIX_FF_LIGHT2, "Activa el cálculo de iluminación de función fija por vértice.", "Enables per-vertex fixed-function lighting.",
    "Active l’éclairage à fonction fixe par sommet.",
    "Aktiviert die Fixed-Function-Beleuchtung pro Vertex.",
    "Attiva l’illuminazione a funzione fissa per vertice.")
TX(T_FIX_FPSCLAMP, "Permite cambiar el límite interno del motor. 0 deja el motor sin tope.", "Allows the engine cap to be changed. 0 uncaps the engine.",
    "Permet de modifier la limite interne du moteur. 0 supprime la limite.",
    "Erlaubt das Ändern der internen Bildratenbegrenzung. 0 hebt die Begrenzung auf.",
    "Consente di modificare il limite interno del motore. 0 rimuove il limite.")
TX(T_FIX_GPU_CONTIG_FIRST, "Da prioridad a la ventana contigua para direcciones asignadas a esa memoria.", "Prioritizes the contiguous window for addresses mapped to that memory.",
    "Donne la priorité à la fenêtre contiguë pour les adresses mappées sur cette mémoire.",
    "Bevorzugt den zusammenhängenden Speicherbereich bei Adressen, die dorthin abgebildet sind.",
    "Dà priorità alla finestra contigua per gli indirizzi mappati in quella memoria.")
TX(T_FIX_GPU_DIAG_TIMERS, "Condiciona los temporizadores de diagnóstico de GPU al modo de medida.", "Gates GPU diagnostic timers on measurement mode.",
    "Active les compteurs de diagnostic du GPU uniquement en mode mesure.",
    "Aktiviert die GPU-Diagnosezeitgeber nur im Messmodus.",
    "Attiva i timer di diagnostica della GPU solo in modalità di misurazione.")
TX(T_FIX_GPU_SURFACE_BOUNDS, "Comprueba los límites de memoria de las superficies de GPU.", "Checks GPU surface memory bounds.",
    "Vérifie les limites mémoire des surfaces GPU.",
    "Prüft die Speichergrenzen der GPU-Oberflächen.",
    "Controlla i limiti di memoria delle superfici della GPU.")
TX(T_FIX_GPU_WAIT, "Espera a la GPU en puntos de sincronización del juego.", "Waits for the GPU at game synchronization points.",
    "Attend le GPU aux points de synchronisation du jeu.",
    "Wartet an den Synchronisationspunkten des Spiels auf die GPU.",
    "Attende la GPU nei punti di sincronizzazione del gioco.")
TX(T_FIX_LAST_SAMPLE, "Conserva la última muestra de una voz al cerrar su bloque.", "Preserves a voice’s last sample at the end of its block.",
    "Conserve le dernier échantillon d’une voix à la fin de son bloc.",
    "Behält das letzte Sample einer Stimme am Ende ihres Blocks bei.",
    "Conserva l’ultimo campione di una voce alla fine del suo blocco.")
TX(T_FIX_MKB_LR, "Distingue los modificadores izquierdo y derecho del teclado.", "Distinguishes left and right keyboard modifiers.",
    "Distingue les touches de modification de gauche et de droite.",
    "Unterscheidet linke und rechte Modifikatortasten.",
    "Distingue i tasti modificatori sinistri da quelli destri.")
TX(T_FIX_PANORAMICA, "Permite ampliar la vista de la cámara 3D al usar un formato panorámico.", "Allows the 3D camera view to widen in a widescreen aspect ratio.",
    "Élargit le champ de la caméra 3D en format panoramique.",
    "Erweitert das Sichtfeld der 3D-Kamera im Breitbildformat.",
    "Amplia il campo visivo della telecamera 3D in formato panoramico.")
TX(T_FIX_PB_BOUNDS, "Limita las lecturas de la cola de comandos NV2A a RAM válida.", "Keeps NV2A command-buffer reads within valid RAM.",
    "Limite les lectures du tampon de commandes NV2A à la RAM valide.",
    "Beschränkt Lesezugriffe des NV2A-Befehlspuffers auf gültigen RAM.",
    "Limita le letture del buffer dei comandi NV2A alla RAM valida.")
TX(T_FIX_PB_HOTSPIN, "Activa la espera breve de la cola de comandos cuando se configura su duración.", "Enables the command-buffer spin wait when a duration is configured.",
    "Active l’attente active du tampon de commandes si une durée est définie.",
    "Aktiviert aktives Warten am Befehlspuffer, wenn eine Dauer eingestellt ist.",
    "Attiva l’attesa attiva del buffer dei comandi quando è impostata una durata.")
TX(T_FIX_PB_INVENTORY_GATE, "Limita el inventario diagnóstico de comandos a sesiones de medida o traza.", "Gates the diagnostic command inventory on measurement or tracing.",
    "Limite l’inventaire des commandes aux sessions de mesure ou de traçage.",
    "Erfasst die Befehlsübersicht nur bei Messungen oder Traces.",
    "Limita l’inventario dei comandi alle sessioni di misurazione o tracciamento.")
TX(T_FIX_PB_WRAP, "Detecta el salto que vuelve al inicio de la cola circular de comandos.", "Detects the jump back to the start of the circular command buffer.",
    "Détecte le saut qui ramène au début du tampon circulaire de commandes.",
    "Erkennt den Sprung an den Anfang des Ringpuffers für Befehle.",
    "Rileva il salto all’inizio del buffer circolare dei comandi.")
TX(T_FIX_QUIET_REPORT, "Suprime el informe NV2A periódico en sesiones normales.", "Suppresses periodic NV2A reporting in normal sessions.",
    "Désactive les rapports périodiques de la NV2A lors des sessions ordinaires.",
    "Unterdrückt regelmäßige NV2A-Berichte im normalen Betrieb.",
    "Sopprime i rapporti periodici NV2A durante le sessioni normali.")
TX(T_FIX_READ_BOUNCE, "Reintenta determinadas lecturas fallidas usando un búfer temporal.", "Retries certain failed reads with a temporary buffer.",
    "Retente certaines lectures ayant échoué avec un tampon temporaire.",
    "Wiederholt bestimmte fehlgeschlagene Lesevorgänge mit einem temporären Puffer.",
    "Ripete alcune letture non riuscite usando un buffer temporaneo.")
TX(T_FIX_RELAUNCH_HANDOFF, "Mantiene la ventana anterior hasta que dibuja el proceso relanzado.", "Keeps the previous window until the relaunched process draws.",
    "Conserve l’ancienne fenêtre jusqu’à ce que le processus redémarré affiche une image.",
    "Behält das vorherige Fenster bei, bis der neu gestartete Prozess ein Bild zeichnet.",
    "Mantiene la finestra precedente finché il processo riavviato disegna un fotogramma.")
TX(T_FIX_SHADOW_PCF, "Filtra los resultados de la comparación de profundidad para las sombras.", "Filters depth-comparison results for the shadow map.",
    "Filtre les résultats de la comparaison de profondeur pour la carte d’ombres.",
    "Filtert die Ergebnisse des Tiefenvergleichs für die Schattenkarte.",
    "Filtra i risultati del confronto di profondità per la mappa delle ombre.")
TX(T_FIX_SHADOW_SOFT, "Suaviza el borde de las sombras con un filtro 3×3 cuando se usa PCF.", "Softens shadow edges with a 3×3 filter when PCF is in use.",
    "Adoucit le contour des ombres avec un filtre 3×3 lorsque le PCF est actif.",
    "Glättet Schattenkanten mit einem 3×3-Filter bei aktivem PCF.",
    "Attenua i bordi delle ombre con un filtro 3×3 quando è attivo il PCF.")
TX(T_FIX_STREAM_STALE, "Evita reutilizar datos antiguos en voces en streaming.", "Avoids reusing stale data in streamed voices.",
    "Évite de réutiliser d’anciennes données pour les voix en flux continu.",
    "Verhindert, dass gestreamte Stimmen veraltete Daten wiederverwenden.",
    "Evita di riutilizzare dati obsoleti per le voci in streaming.")
TX(T_FIX_SW_METHODS, "Actualiza los registros de la NV2A para métodos de software que usa el juego.", "Updates NV2A registers for software methods used by the game.",
    "Met à jour les registres de la NV2A pour les méthodes logicielles utilisées par le jeu.",
    "Aktualisiert NV2A-Register für die vom Spiel verwendeten Softwaremethoden.",
    "Aggiorna i registri NV2A per i metodi software usati dal gioco.")
TX(T_FIX_T16_PRESENT_DIAG, "Detalla el estado de presentación al inspeccionar una captura.", "Details presentation state when inspecting a capture.",
    "Détaille l’état de présentation lors de l’examen d’une capture.",
    "Zeigt bei der Analyse einer Aufnahme Details zur Bildausgabe.",
    "Mostra i dettagli dello stato di presentazione durante l’analisi di una cattura.")
TX(T_FIX_T16_SWAMP_DIAG, "Registra niebla, recortes y geometría al inspeccionar el pantano.", "Logs fog, cutouts and geometry during swamp inspection.",
    "Journalise le brouillard, les découpes et la géométrie lors de l’examen du marais.",
    "Protokolliert Nebel, Ausschnitte und Geometrie bei der Analyse des Sumpfs.",
    "Registra nebbia, ritagli e geometria durante l’analisi della palude.")
TX(T_FIX_T16_WATER_DIAG, "Registra los shaders de los dibujos candidatos a agua al inspeccionar.", "Logs shaders from candidate water draws during inspection.",
    "Journalise les shaders des appels de rendu susceptibles de dessiner l’eau.",
    "Protokolliert Shader von Zeichenaufrufen, die möglicherweise Wasser darstellen.",
    "Registra gli shader delle chiamate di disegno che potrebbero rappresentare l’acqua.")
TX(T_FIX_TEX_LOD, "Aplica el nivel y sesgo de mipmap indicado por la NV2A.", "Applies the NV2A mip level and bias.",
    "Applique le niveau de mipmap et le biais indiqués par la NV2A.",
    "Übernimmt Mipmap-Stufe und Bias der NV2A.",
    "Applica il livello mipmap e il bias indicati dalla NV2A.")
TX(T_FIX_TEXGEN, "Genera coordenadas de textura a partir de posición o normales.", "Generates texture coordinates from position or normals.",
    "Génère les coordonnées de texture à partir de la position ou des normales.",
    "Erzeugt Texturkoordinaten aus Position oder Normalen.",
    "Genera le coordinate della texture a partire dalla posizione o dalle normali.")
TX(T_FIX_TEXSUM_FULL, "Comprueba por completo las texturas lineales pequeñas para detectar cambios como los del texto inicial.", "Checks small linear textures in full to detect changes such as those in the opening crawl.",
    "Vérifie intégralement les petites textures linéaires pour détecter les changements, comme ceux du texte défilant d’introduction.",
    "Prüft kleine lineare Texturen vollständig auf Änderungen, etwa im Lauftext zu Beginn.",
    "Controlla per intero le piccole texture lineari per rilevare modifiche come quelle del testo scorrevole iniziale.")
TX(T_FIX_UNHANDLED_GATE, "Limita el registro de métodos pendientes a sesiones de diagnóstico.", "Gates logging of unhandled methods on diagnostic sessions.",
    "Journalise les méthodes non prises en charge uniquement pendant les diagnostics.",
    "Protokolliert unbehandelte Methoden nur in Diagnosesitzungen.",
    "Registra i metodi non gestiti solo durante le sessioni di diagnostica.")
TX(T_FIX_VERTEX_FETCH_PLAN, "Agrupa las lecturas de memoria de los atributos de vértice.", "Groups memory reads for vertex attributes.",
    "Regroupe les lectures mémoire des attributs de sommet.",
    "Fasst Speicherlesezugriffe für Vertexattribute zusammen.",
    "Raggruppa le letture dalla memoria degli attributi dei vertici.")
TX(T_FIX_VOLUME_TEX, "Muestrea texturas volumétricas como texturas 3D en modos compatibles.", "Samples volume textures as 3D textures in supported modes.",
    "Échantillonne les textures volumiques comme des textures 3D dans les modes compatibles.",
    "Tastet Volumentexturen in unterstützten Modi als 3D-Texturen ab.",
    "Campiona le texture volumetriche come texture 3D nelle modalità compatibili.")
TX(T_FIX_WALK_CLASSIFY, "Clasifica los comandos NV2A con una tabla precalculada.", "Classifies NV2A commands with a precomputed table.",
    "Classe les commandes NV2A à l’aide d’une table précalculée.",
    "Klassifiziert NV2A-Befehle anhand einer vorberechneten Tabelle.",
    "Classifica i comandi NV2A con una tabella precalcolata.")
TX(T_FIX_WALK_FF_DIRTY, "Marca los cambios de estado de función fija mediante una tabla.", "Tracks fixed-function state changes with a lookup table.",
    "Suit les changements d’état de la fonction fixe à l’aide d’une table.",
    "Erfasst Fixed-Function-Zustandsänderungen über eine Nachschlagetabelle.",
    "Tiene traccia dei cambiamenti di stato a funzione fissa tramite una tabella.")
TX(T_FIX_WALK_INDEX, "Procesa índices de vértice con una ruta directa al recorrer comandos.", "Uses a direct path for vertex indices when walking commands.",
    "Traite directement les indices de sommets lors du parcours des commandes.",
    "Verarbeitet Vertexindizes beim Durchlaufen der Befehle direkt.",
    "Elabora direttamente gli indici dei vertici durante la scansione dei comandi.")
TX(T_FIX_ZBIAS_FLOAT, "Decodifica el sesgo de profundidad como número de coma flotante.", "Decodes depth bias as a floating-point value.",
    "Décode le biais de profondeur en nombre à virgule flottante.",
    "Dekodiert den Tiefenbias als Gleitkommazahl.",
    "Decodifica il bias di profondità come numero in virgola mobile.")
TX(T_FIX_ZBIAS_SLOPE, "Aplica el sesgo de profundidad que depende de la pendiente.", "Applies slope-dependent depth bias.",
    "Applique le biais de profondeur lié à la pente.",
    "Wendet den neigungsabhängigen Tiefenbias an.",
    "Applica il bias di profondità dipendente dalla pendenza.")
TX(T_FIX_ZBIAS_UNITS, "Convierte el sesgo de profundidad a las unidades del formato de profundidad.", "Converts depth bias to the units of the depth format.",
    "Convertit le biais de profondeur dans les unités du format de profondeur.",
    "Rechnet den Tiefenbias in die Einheiten des Tiefenformats um.",
    "Converte il bias di profondità nelle unità del formato di profondità.")
TX(T_FIX_BOOT_MENU, "Muestra el logo de LucasArts del arranque en 4:3, como en la Xbox, en vez de estirado (issue #9).", "Shows the LucasArts logo at start-up at 4:3, as on the Xbox, instead of stretched (issue #9).",
    "Affiche le logo LucasArts du démarrage en 4:3, comme sur la Xbox, au lieu de l’étirer (issue #9).",
    "Zeigt das LucasArts-Logo beim Start in 4:3 wie auf der Xbox statt gestreckt (Issue #9).",
    "Mostra il logo LucasArts all’avvio in 4:3, come su Xbox, invece che stirato (issue #9).")
TX(T_FIX_MENU_CAMERA, "En panorámico, el menú y el logo usan la cámara original en vez de verse estirados (issue #9).", "In widescreen, the menu and logo keep the original camera instead of looking stretched (issue #9).",
    "En panoramique, le menu et le logo gardent la caméra d’origine au lieu d’être étirés (issue #9).",
    "Im Breitbild behalten Menü und Logo die Originalkamera, statt gestreckt zu wirken (Issue #9).",
    "In panoramico, menu e logo mantengono la telecamera originale invece di apparire stirati (issue #9).")
TX(T_FIX_PB_BULK_REGS, "Procesa en bloque los registros de la GPU: más FPS en combate.", "Processes GPU registers in bulk: higher frame rate in combat.",
    "Traite les registres du GPU par blocs : plus d’images par seconde en combat.",
    "Verarbeitet GPU-Register blockweise: mehr Bilder pro Sekunde im Kampf.",
    "Elabora i registri della GPU in blocco: più FPS in combattimento.")
TX(T_FIX_STREAM_OFF, "Vacía el sonido en streaming al pararlo, para que no se repitan trozos de audio anteriores.", "Empties streamed audio when it stops, so old audio chunks are not replayed.",
    "Vide l’audio en streaming à l’arrêt, pour ne pas rejouer d’anciens morceaux.",
    "Leert gestreamten Ton beim Stoppen, damit alte Tonstücke nicht erneut abgespielt werden.",
    "Svuota l’audio in streaming quando si ferma, così i vecchi pezzi audio non vengono ripetuti.")
TX(T_FIX_ZONLY_CLEAR, "Conserva el color al limpiar solo la profundidad.", "Preserves color during a depth-only clear.",
    "Préserve la couleur lorsque seule la profondeur est effacée.",
    "Behält die Farbe bei, wenn nur die Tiefe gelöscht wird.",
    "Conserva il colore quando viene azzerata solo la profondità.")
TX(T_NAV_CREDITOS,      "Créditos y licencias", "Credits and licences",
    "Crédits et licences",
    "Mitwirkende und Lizenzen",
    "Riconoscimenti e licenze")
TX(T_GUARDAR,           "Guardar", "Save",
    "Enregistrer",
    "Speichern",
    "Salva")
TX(T_DESCARTAR,         "Descartar cambios", "Discard changes",
    "Annuler les modifications",
    "Änderungen verwerfen",
    "Annulla modifiche")
TX(T_CERRAR,            "Cerrar", "Close",
    "Fermer",
    "Schließen",
    "Chiudi")
TX(T_SIN_CAMBIOS,       "Sin cambios por guardar.", "No unsaved changes.",
    "Aucune modification à enregistrer.",
    "Keine ungespeicherten Änderungen.",
    "Nessuna modifica da salvare.")
TX(T_HAY_CAMBIOS,       "Hay cambios sin guardar (Ctrl+S guarda).", "There are unsaved changes (Ctrl+S saves).",
    "Des modifications restent à enregistrer (Ctrl+S).",
    "Es gibt ungespeicherte Änderungen (Strg+S zum Speichern).",
    "Ci sono modifiche da salvare (Ctrl+S per salvare).")
TX(T_LEIDOS,            "Ajustes leídos.", "Settings loaded.",
    "Paramètres chargés.",
    "Einstellungen geladen.",
    "Impostazioni caricate.")
TX(T_DESCARTADOS,       "Cambios descartados.", "Changes discarded.",
    "Modifications annulées.",
    "Änderungen verworfen.",
    "Modifiche annullate.")
TX(T_GUARDADO,          "Guardado en %ls.", "Saved to %ls.",
    "Enregistré dans %ls.",
    "In %ls gespeichert.",
    "Salvato in %ls.")
TX(T_GUARDADO_LOCAL,    "Windows no dejó escribir en %ls (error %lu; puede ser el Acceso controlado a carpetas). Guardado en %ls, que el lanzador también lee.",
                        "Windows did not allow writing to %ls (error %lu; it may be Controlled folder access). Saved to %ls, which the launcher also reads.",
    "Windows a refusé l’écriture dans %ls (erreur %lu, peut-être à cause de l’accès contrôlé aux dossiers). Enregistrement dans %ls, que le lanceur lit aussi.",
    "Windows hat das Schreiben nach %ls verweigert (Fehler %lu, möglicherweise wegen des überwachten Ordnerzugriffs). Gespeichert in %ls. Der Launcher liest auch diese Datei.",
    "Windows ha impedito la scrittura in %ls (errore %lu, forse per l’accesso controllato alle cartelle). Salvataggio in %ls, un percorso letto anche dall’avviatore.")
TX(T_NO_GUARDADO,       "No pude guardar los ajustes (error %lu).", "Could not save the settings (error %lu).",
    "Impossible d’enregistrer les paramètres (erreur %lu).",
    "Einstellungen konnten nicht gespeichert werden (Fehler %lu).",
    "Impossibile salvare le impostazioni (errore %lu).")
TX(T_PREG_SALIR,        "Hay cambios sin guardar. ¿Guardarlos antes de cerrar?", "There are unsaved changes. Save them before closing?",
    "Des modifications restent à enregistrer. Les enregistrer avant de fermer ?",
    "Es gibt ungespeicherte Änderungen. Vor dem Schließen speichern?",
    "Ci sono modifiche da salvare. Salvarle prima di chiudere?")
TX(T_RECOMENDADO,       "Recomendado: ", "Recommended: ",
    "Recommandé : ",
    "Empfohlen: ",
    "Consigliato: ")
TX(T_RECOMENDADO_SUF,   " (recomendado)", " (recommended)",
    " (recommandé)",
    " (empfohlen)",
    " (consigliato)")
TX(T_VACIO_DEFECTO,     "vacío (lo de siempre)", "empty (the usual)",
    "vide (valeur habituelle)",
    "leer (wie üblich)",
    "vuoto (valore abituale)")
TX(T_ELEGIR_CARPETA,    "Elegir…", "Browse…",
    "Parcourir…",
    "Durchsuchen…",
    "Sfoglia…")
TX(T_VALOR_NO_VALE,     "«%ls» no vale aquí (%ls). Al salir del campo vuelve el valor anterior.", "“%ls” is not valid here (%ls). Leaving the field restores the previous value.",
    "« %ls » est invalide ici (%ls). La valeur précédente est rétablie en quittant le champ.",
    "„%ls“ ist hier ungültig (%ls). Beim Verlassen des Felds wird der vorherige Wert wiederhergestellt.",
    "«%ls» non è valido qui (%ls). All’uscita dal campo viene ripristinato il valore precedente.")
TX(T_RANGO,             "de %ls a %ls", "from %ls to %ls",
    "de %ls à %ls",
    "von %ls bis %ls",
    "da %ls a %ls")
TX(T_TEXTO_MAL,         "texto no válido", "invalid text",
    "texte invalide",
    "ungültiger Text",
    "testo non valido")
TX(T_NINGUNA,           "(ninguna)", "(none)",
    "(aucune)",
    "(keine)",
    "(nessuno)")
TX(T_TECLA_REPETIDA,    "Ojo: esta tecla también está en «%ls».", "Note: this key is also used for “%ls”.",
    "Cette touche est aussi utilisée pour « %ls ».",
    "Diese Taste ist auch „%ls“ zugewiesen.",
    "Questo tasto è assegnato anche a «%ls».")
TX(T_SI,                "sí", "yes",
    "oui",
    "ja",
    "sì")
TX(T_NO,                "no", "no",
    "non",
    "nein",
    "no")
TX(T_ERROR,             "Error", "Error",
    "Erreur",
    "Fehler",
    "Errore")
TX(T_AVISO,             "Aviso", "Warning",
    "Avertissement",
    "Warnung",
    "Avviso")
TX(T_OCUPADO,           "Ya hay una tarea en marcha: espera a que termine.", "A task is already running: wait for it to finish.",
    "Une tâche est déjà en cours. Attendez la fin.",
    "Ein Vorgang läuft bereits. Warte, bis er abgeschlossen ist.",
    "È già in corso un’operazione. Attendi che finisca.")
TX(T_TAREA_EN_MARCHA,   "Hay una tarea en marcha. ¿Cerrar de todos modos? (se cancela)", "A task is running. Close anyway? (it will be cancelled)",
    "Une tâche est en cours. Fermer et l’annuler ?",
    "Ein Vorgang läuft. Abbrechen und schließen?",
    "È in corso un’operazione. Annullarla e chiudere?")
TX(T_CANCELADO,         "Cancelado.", "Cancelled.",
    "Annulé.",
    "Abgebrochen.",
    "Annullato.")
TX(T_JUEGO_ABIERTO_AVISO,"El juego está abierto: los cambios se notarán la próxima vez que lo abras.", "The game is running: changes apply the next time you start it.",
    "Le jeu est ouvert. Les modifications s’appliqueront au prochain lancement.",
    "Das Spiel läuft. Die Änderungen gelten beim nächsten Start.",
    "Il gioco è in esecuzione. Le modifiche verranno applicate al prossimo avvio.")

/* ---- Jugar ---- */
TX(T_JUGAR,             "Jugar", "Play",
    "Jouer",
    "Spielen",
    "Gioca")
TX(T_VOLVER_JUEGO,      "Volver al juego (F7)", "Back to the game (F7)",
    "Retour au jeu (F7)",
    "Zurück zum Spiel (F7)",
    "Torna al gioco (F7)")
TX(T_MENU_PAUSA,        "Juego en pausa. F7, Esc, el botón de abajo o B/Start en el mando para volver. Cruceta: moverse; A: pulsar; LB/RB: página.",
                        "Game paused. F7, Esc, the button below or B/Start on the pad to go back. D-pad: move; A: press; LB/RB: page.",
    "Jeu en pause. F7, Échap, le bouton ci-dessous ou B/Start sur la manette pour revenir. Croix : se déplacer ; A : valider ; LB/RB : page.",
    "Spiel pausiert. F7, Esc, die Schaltfläche unten oder B/Start am Controller, um zurückzukehren. Steuerkreuz: bewegen; A: drücken; LB/RB: Seite.",
    "Gioco in pausa. F7, Esc, il pulsante in basso o B/Start sul controller per tornare. Croce: muoversi; A: premere; LB/RB: pagina.")
TX(T_MENU_GUARDAR,      "Hay cambios sin guardar. ¿Guardarlos?", "There are unsaved changes. Save them?",
    "Des modifications ne sont pas enregistrées. Les enregistrer ?",
    "Es gibt ungespeicherte Änderungen. Speichern?",
    "Ci sono modifiche non salvate. Salvarle?")
TX(T_MENU_REINICIAR,    "El juego lee los ajustes al arrancar. ¿Reiniciarlo ahora para aplicarlos? Se pierde lo jugado desde la última partida guardada.\n\nNo: seguir jugando y aplicarlos la próxima vez.",
                        "The game reads its settings when it starts. Restart it now to apply them? Progress since your last save is lost.\n\nNo: keep playing and apply them next time.",
    "Le jeu lit ses réglages au démarrage. Le redémarrer maintenant pour les appliquer ? La progression depuis la dernière sauvegarde sera perdue.\n\nNon : continuer et les appliquer la prochaine fois.",
    "Das Spiel liest die Einstellungen beim Start. Jetzt neu starten, um sie zu übernehmen? Der Fortschritt seit dem letzten Speichern geht verloren.\n\nNein: weiterspielen und sie beim nächsten Mal übernehmen.",
    "Il gioco legge le impostazioni all’avvio. Riavviarlo ora per applicarle? I progressi dall’ultimo salvataggio andranno persi.\n\nNo: continuare a giocare e applicarle la prossima volta.")
TX(T_MENU_REINICIANDO,  "Reiniciando el juego con los ajustes nuevos…", "Restarting the game with the new settings…",
    "Redémarrage du jeu avec les nouveaux réglages…",
    "Spiel wird mit den neuen Einstellungen neu gestartet …",
    "Riavvio del gioco con le nuove impostazioni…")
TX(T_JUGAR_MEDIR,       "Jugar y medir", "Play and measure",
    "Jouer et mesurer",
    "Spielen und messen",
    "Gioca e misura")
#ifdef OBIWAN_FUSION
TX(T_JUGAR_AYUDA, "Jugar guarda tus ajustes e inicia el juego en esta ventana. Jugar y medir guarda un registro de rendimiento.", "Play saves your settings and starts the game in this window. Play and measure saves a performance log.",
    "Le bouton Jouer enregistre vos paramètres et lance le jeu dans cette fenêtre. Jouer et mesurer enregistre un journal des performances.",
    "Spielen speichert deine Einstellungen und startet das Spiel in diesem Fenster. Spielen und messen speichert ein Leistungsprotokoll.",
    "Gioca salva le impostazioni e avvia il gioco in questa finestra. Gioca e misura salva un registro delle prestazioni.")
#else
TX(T_JUGAR_AYUDA, "El botón Jugar guarda los ajustes y abre «Jugar Obi-Wan.exe». Jugar y medir usa el script del lanzador y abre la carpeta con los resultados al terminar.", "The Play button saves your settings and opens “Jugar Obi-Wan.exe”. Play and measure uses the launcher script and opens the results folder when it finishes.",
    "Le bouton Jouer enregistre vos paramètres et ouvre « Jugar Obi-Wan.exe ». Jouer et mesurer utilise le script du lanceur, puis ouvre le dossier des résultats.",
    "Spielen speichert deine Einstellungen und öffnet „Jugar Obi-Wan.exe“. Spielen und messen verwendet das Launcher-Skript und öffnet anschließend den Ergebnisordner.",
    "Gioca salva le impostazioni e apre «Jugar Obi-Wan.exe». Gioca e misura usa lo script di avvio e al termine apre la cartella dei risultati.")
#endif
TX(T_LISTO,             "Listo para jugar", "Ready to play",
    "Prêt à jouer",
    "Spielbereit",
    "Pronto per giocare")
TX(T_NO_LISTO,          "Falta algo para jugar: mira lo que sale en rojo", "Something is missing: look at the red lines",
    "Il manque un élément pour jouer. Vérifiez les lignes rouges.",
    "Zum Spielen fehlt etwas. Prüfe die roten Zeilen.",
    "Manca qualcosa per giocare. Controlla le righe in rosso.")
TX(T_ESTADO_JUEGO,      "Estado del juego", "Game status",
    "État du jeu",
    "Spielstatus",
    "Stato del gioco")
TX(T_LANZADOR,          "Lanzador", "Launcher",
    "Lanceur",
    "Launcher",
    "Avviatore")
TX(T_COMPILADO,         "Juego compilado", "Built game",
    "Jeu compilé",
    "Kompiliertes Spiel",
    "Gioco compilato")
TX(T_EDICION,           "Edición", "Edition",
    "Édition",
    "Edition",
    "Edizione")
TX(T_CARPETA_JUEGO,     "Carpeta del juego", "Game folder",
    "Dossier du jeu",
    "Spielordner",
    "Cartella del gioco")
TX(T_FIRMA,             "Firma del default.xbe", "default.xbe signature",
    "Signature de default.xbe",
    "Signatur von default.xbe",
    "Firma di default.xbe")
TX(T_ARCHIVOS,          "Archivos del juego", "Game files",
    "Fichiers du jeu",
    "Spieldateien",
    "File del gioco")
TX(T_PARTIDAS,          "Partidas", "Saves",
    "Sauvegardes",
    "Spielstände",
    "Salvataggi")
TX(T_AJUSTES,           "Ajustes", "Settings",
    "Paramètres",
    "Einstellungen",
    "Impostazioni")
TX(T_ABIERTO,           "Juego abierto ahora", "Game running now",
    "Jeu en cours d’exécution",
    "Spiel läuft gerade",
    "Gioco in esecuzione")
TX(T_ENCONTRADO,        "%ls (encontrado)", "%ls (found)",
    "%ls (trouvé)",
    "%ls (gefunden)",
    "%ls (trovato)")
TX(T_FALTA,             "%ls (falta)", "%ls (missing)",
    "%ls (manquant)",
    "%ls (fehlt)",
    "%ls (mancante)")
TX(T_COMPILADO_V,       "%ls · %.1f MB · %ls", "%ls · %.1f MB · %ls",
    "%ls · %.1f Mo · %ls",
    "%ls · %.1f MB · %ls",
    "%ls · %.1f MB · %ls")
TX(T_FIRMA_OK,          "%ls (firma correcta)", "%ls (signature matches)",
    "%ls (signature valide)",
    "%ls (Signatur stimmt überein)",
    "%ls (firma corrispondente)")
TX(T_FIRMA_DESCONOCIDA, "desconocida: no es de ninguna edición conocida", "unknown: it matches no known edition",
    "inconnue : ne correspond à aucune édition connue",
    "unbekannt: passt zu keiner bekannten Edition",
    "sconosciuta: non corrisponde a nessuna edizione nota")
TX(T_FIRMA_PAL,         "%ls: falta compilar la edición PAL", "%ls: the PAL edition is not built yet",
    "%ls : l’édition PAL reste à compiler",
    "%ls: Die PAL-Edition muss noch kompiliert werden",
    "%ls: l’edizione PAL deve ancora essere compilata")
TX(T_FIRMA_NO_XBE,      "no hay default.xbe", "there is no default.xbe",
    "default.xbe est absent",
    "default.xbe fehlt",
    "default.xbe mancante")
TX(T_SIN_CARPETA,       "no hay carpeta del juego (usa Idioma > Importar ISO)", "no game folder (use Language > Import ISO)",
    "dossier du jeu absent (utilisez Langue > Importer une ISO)",
    "Spielordner fehlt (Sprache > ISO importieren verwenden)",
    "cartella del gioco mancante (usa Lingua > Importa ISO)")
TX(T_ARCH_OK, "%d archivos con el tamaño correcto (comprobación completa en Diagnóstico)", "%d files with the right size (full check in Diagnostics)",
    "%d fichiers de taille correcte (vérification complète dans Diagnostic)",
    "%d Dateien mit passender Größe (vollständige Prüfung unter Diagnose)",
    "%d file con dimensioni corrette (verifica completa in Diagnostica)")
TX(T_ARCH_MAL, "%d de %d archivos cambiados o que faltan. Usa Diagnóstico > Verificar.", "%d of %d files changed or missing. Use Diagnostics > Verify.",
    "%d fichiers sur %d ont changé ou sont absents. Utilisez Diagnostic > Vérifier les fichiers du jeu.",
    "%d von %d Dateien wurden geändert oder fehlen. Öffne Diagnose > Spieldateien prüfen.",
    "%d file su %d sono modificati o mancanti. Usa Diagnostica > Verifica i file del gioco.")
TX(T_ARCH_SIN,          "sin EXTRACCION.json: no puedo comprobar los archivos", "no EXTRACCION.json: the files cannot be checked",
    "EXTRACCION.json absent : impossible de vérifier les fichiers",
    "EXTRACCION.json fehlt: Dateien können nicht geprüft werden",
    "EXTRACCION.json mancante: impossibile verificare i file")
TX(T_PART_N,            "%d archivos en %ls", "%d files in %ls",
    "%d fichiers dans %ls",
    "%d Dateien in %ls",
    "%d file in %ls")
TX(T_PART_VACIA,        "todavía no hay partidas (%ls)", "no saves yet (%ls)",
    "aucune sauvegarde pour le moment (%ls)",
    "noch keine Spielstände (%ls)",
    "nessun salvataggio per ora (%ls)")
TX(T_INI_NO, "Sin obiwan.ini. Se aplican los valores por defecto.", "No obiwan.ini. Defaults apply.",
    "Fichier obiwan.ini absent. Les valeurs par défaut s’appliquent.",
    "obiwan.ini fehlt. Die Standardeinstellungen gelten.",
    "File obiwan.ini mancante. Si applicano i valori predefiniti.")
TX(T_INI_N,             "%d ajustes distintos del de por defecto (%ls)", "%d settings differ from the default (%ls)",
    "%d paramètres diffèrent des valeurs par défaut (%ls)",
    "%d Einstellungen weichen vom Standard ab (%ls)",
    "%d impostazioni differiscono dai valori predefiniti (%ls)")
TX(T_INI_DEFECTO,       "todo por defecto (%ls)", "all defaults (%ls)",
    "toutes les valeurs par défaut (%ls)",
    "alle Einstellungen auf Standard (%ls)",
    "tutti i valori predefiniti (%ls)")
TX(T_INI_AVISOS,        "obiwan.ini tiene %d avisos (valores que no valen): se usan los de por defecto", "obiwan.ini has %d warnings (invalid values): the defaults are used",
    "obiwan.ini contient %d avertissements pour des valeurs invalides. Les valeurs par défaut sont utilisées.",
    "obiwan.ini enthält %d Warnungen zu ungültigen Werten. Es gelten die Standardwerte.",
    "obiwan.ini contiene %d avvisi per valori non validi. Si usano i valori predefiniti.")
TX(T_ABIERTO_SI,        "sí: ciérralo antes de medir o importar", "yes: close it before measuring or importing",
    "oui : fermez-le avant de mesurer ou d’importer",
    "ja: vor dem Messen oder Importieren schließen",
    "sì: chiudilo prima di misurare o importare")
TX(T_ULTIMA,            "Última partida", "Last game",
    "Dernière session",
    "Letzte Spielsitzung",
    "Ultima sessione di gioco")
TX(T_ULT_NINGUNA, "Todavía no hay registros de partidas.", "No game logs yet.",
    "Aucun journal de jeu pour le moment.",
    "Noch keine Spielprotokolle vorhanden.",
    "Nessun registro di gioco per ora.")
TX(T_ULT_FECHA,         "Fecha", "Date",
    "Date",
    "Datum",
    "Data")
TX(T_ULT_RESULTADO,     "Resultado", "Result",
    "Résultat",
    "Ergebnis",
    "Risultato")
TX(T_ULT_BIEN,          "cerró bien (código 0)", "closed fine (code 0)",
    "fermeture normale (code 0)",
    "ordnungsgemäß beendet (Code 0)",
    "chiusura regolare (codice 0)")
TX(T_ULT_ERROR,         "terminó con error (código %lu)", "ended with an error (code %lu)",
    "terminé avec une erreur (code %lu)",
    "mit einem Fehler beendet (Code %lu)",
    "terminato con un errore (codice %lu)")
TX(T_ULT_SIN,           "sin línea de cierre: sigue abierto o se cortó", "no closing line: still running or cut off",
    "fin absente du journal : le jeu tourne encore ou a été interrompu",
    "kein Abschlusseintrag: läuft noch oder wurde unterbrochen",
    "nessuna riga di chiusura: ancora in esecuzione o interrotto")
TX(T_ULT_FPS,           "Imágenes por segundo (media)", "Frames per second (average)",
    "Images par seconde (moyenne)",
    "Bilder pro Sekunde (Durchschnitt)",
    "Fotogrammi al secondo (media)")
TX(T_ULT_FPS_V,         "%.1f (media de %d medidas cada pocos segundos)", "%.1f (average of %d readings a few seconds apart)",
    "%.1f (moyenne de %d relevés à quelques secondes d’intervalle)",
    "%.1f (Durchschnitt aus %d Messungen im Abstand weniger Sekunden)",
    "%.1f (media di %d rilevazioni a distanza di pochi secondi)")
TX(T_SIN_DATOS,         "sin datos", "no data",
    "aucune donnée",
    "keine Daten",
    "nessun dato")
TX(T_ULT_TIRONES,       "Tirones", "Stutters",
    "Saccades",
    "Ruckler",
    "Scatti")
TX(T_ULT_TIRONES_V,     "%lu imágenes de más de 33 ms (%lu de más de 50 ms) de %lu", "%lu frames over 33 ms (%lu over 50 ms) out of %lu",
    "%lu images de plus de 33 ms (%lu de plus de 50 ms) sur %lu",
    "%lu Bilder über 33 ms (%lu über 50 ms) von insgesamt %lu",
    "%lu fotogrammi oltre 33 ms (%lu oltre 50 ms) su %lu")
TX(T_ULT_TIRONES_NO,    "sin datos: usa Jugar y medir", "no data: use Play and measure",
    "aucune donnée : utilisez Jouer et mesurer",
    "keine Daten: Spielen und messen verwenden",
    "nessun dato: usa Gioca e misura")
TX(T_ULT_MODO,          "Modo", "Mode",
    "Mode",
    "Modus",
    "Modalità")
TX(T_ABRIR_LOG,         "Abrir log", "Open log",
    "Ouvrir le journal",
    "Protokoll öffnen",
    "Apri registro")
TX(T_ABRIR_LOGS,        "Abrir carpeta de logs", "Open logs folder",
    "Ouvrir le dossier des journaux",
    "Protokollordner öffnen",
    "Apri cartella dei registri")
TX(T_COMPROBAR,         "Comprobar de nuevo", "Check again",
    "Vérifier à nouveau",
    "Erneut prüfen",
    "Controlla di nuovo")
TX(T_JUEGO_YA_ABIERTO,  "El juego ya está abierto.", "The game is already running.",
    "Le jeu est déjà ouvert.",
    "Das Spiel läuft bereits.",
    "Il gioco è già in esecuzione.")
TX(T_GAME_EXIT_OK, "Has vuelto al configurador.", "Back to settings.",
    "Retour aux paramètres.",
    "Zurück zu den Einstellungen.",
    "Ritorno alle impostazioni.")
TX(T_GAME_EXIT_ERROR, "El juego se cerró con un error. Puedes consultar el registro en Diagnóstico.",
                      "The game stopped with an error. See the log under Diagnostics.",
    "Le jeu s’est arrêté sur une erreur. Consultez le journal dans Diagnostic.",
    "Das Spiel wurde mit einem Fehler beendet. Das Protokoll findest du unter Diagnose.",
    "Il gioco si è arrestato con un errore. Consulta il registro in Diagnostica.")
TX(T_NO_ENCUENTRO,      "No encuentro «%ls».", "Cannot find “%ls”.",
    "Impossible de trouver « %ls ».",
    "„%ls“ wurde nicht gefunden.",
    "Impossibile trovare «%ls».")
TX(T_ABIERTO_OK,        "Abierto «%ls».", "Opened “%ls”.",
    "« %ls » ouvert.",
    "„%ls“ geöffnet.",
    "«%ls» aperto.")

/* ---- Pantalla ---- */
TX(T_NOTA_PANTALLA,     "Pantalla completa sin bordes ocupa todo el monitor. F11 o Alt+Intro cambian de modo. Al cargar un nivel, la ventana conserva su modo y posición.",
                        "Borderless fullscreen covers the entire monitor. F11 or Alt+Enter switches modes. The window keeps its mode and position when a level loads.",
    "Le plein écran sans bordure occupe tout le moniteur. F11 ou Alt+Entrée change de mode. La fenêtre conserve son mode et sa position au chargement d’un niveau.",
    "Randloses Vollbild füllt den ganzen Monitor aus. F11 oder Alt+Eingabe wechselt den Modus. Beim Laden eines Levels behält das Fenster seinen Modus und seine Position.",
    "Lo schermo intero senza bordi occupa tutto il monitor. F11 o Alt+Invio cambia modalità. La finestra mantiene modalità e posizione al caricamento di un livello.")
TX(T_MONITORES,         "Monitores que ve Windows: %ls", "Monitors Windows sees: %ls",
    "Moniteurs détectés par Windows : %ls",
    "Von Windows erkannte Monitore: %ls",
    "Monitor rilevati da Windows: %ls")
TX(T_PRINCIPAL,         "principal", "main",
    "principal",
    "primär",
    "principale")

/* ---- Gráficos ---- */
TX(T_NOTA_ULTRA,        "Texturas Ultra: no salen porque no existe un pack de texturas para Obi-Wan (el código de texturas Ultra viene de otro juego y su pack es de ese juego).",
                        "Ultra textures: not shown because no texture pack exists for Obi-Wan (the Ultra texture code comes from another game and its pack belongs to that game).",
    "Textures Ultra : aucun pack n’existe pour Obi-Wan. Le code des textures Ultra et son pack viennent d’un autre jeu.",
    "Ultra-Texturen: Für Obi-Wan gibt es kein Texturpaket. Der Code für Ultra-Texturen und das zugehörige Paket stammen aus einem anderen Spiel.",
    "Texture Ultra: per Obi-Wan non esiste un pacchetto. Il codice delle texture Ultra e il relativo pacchetto provengono da un altro gioco.")
TX(T_NOTA_ARREGLOS,     "Los arreglos gráficos (TEX_LOD, SHADOW_PCF…) van encendidos y solo se pueden apagar en Desarrollador, para comparar.",
                        "The graphics fixes (TEX_LOD, SHADOW_PCF…) are on and can only be turned off in Developer, to compare.",
    "Les correctifs graphiques (TEX_LOD, SHADOW_PCF…) sont actifs. Vous pouvez les désactiver dans les options développeur pour comparer.",
    "Die Grafikkorrekturen (TEX_LOD, SHADOW_PCF…) sind aktiv. Zum Vergleich kannst du sie in den Entwickleroptionen ausschalten.",
    "Le correzioni grafiche (TEX_LOD, SHADOW_PCF…) sono attive. Puoi disattivarle nelle opzioni sviluppatore per confrontare i risultati.")
TX(T_SEC_CALIDAD,       "Calidad de imagen", "Image quality",
    "Qualité d’image",
    "Bildqualität",
    "Qualità dell’immagine")
TX(T_SEC_IMAGEN, "Ajustes de imagen y HDR", "Picture and HDR settings",
    "Réglages de l’image et du HDR",
    "Bild- und HDR-Einstellungen",
    "Impostazioni immagine e HDR")
TX(T_SEC_AVANZADO,      "Avanzado", "Advanced",
    "Avancé",
    "Erweitert",
    "Avanzate")

/* ---- Audio ---- */
TX(T_PROBAR_SONIDO,     "Probar sonido", "Test sound",
    "Tester le son",
    "Ton testen",
    "Prova audio")
TX(T_PROBAR_SONIDO_AYUDA,"Toca un tono corto en la salida y con el volumen elegidos (aunque no estén guardados). No usa el juego.",
                        "Plays a short tone on the chosen output at the chosen volume (even if not saved). It does not use the game.",
    "Émet une tonalité brève sur la sortie et au volume choisis, même sans les enregistrer. Le jeu reste fermé.",
    "Spielt auf dem gewählten Ausgabegerät einen kurzen Ton in der eingestellten Lautstärke ab, auch ohne zu speichern. Das Spiel bleibt geschlossen.",
    "Riproduce un breve tono sull’uscita e al volume scelti, anche se non sono stati salvati. Il gioco rimane chiuso.")
TX(T_PREDETERMINADA,    "Predeterminada de Windows", "Windows default",
    "Sortie par défaut de Windows",
    "Windows-Standardgerät",
    "Uscita predefinita di Windows")
TX(T_NO_CONECTADA,      "%ls (no conectada)", "%ls (not connected)",
    "%ls (non connectée)",
    "%ls (nicht verbunden)",
    "%ls (non collegata)")
TX(T_SONIDO_OK,         "Sonó en: %ls, al %d %%.", "Played on: %ls, at %d %%.",
    "Tonalité émise sur %ls à %d %%.",
    "Ton auf %ls bei %d %% abgespielt.",
    "Tono riprodotto su %ls al %d %%.")
TX(T_SONIDO_MAL,        "No pude tocar el tono (error 0x%08lX).", "Could not play the tone (error 0x%08lX).",
    "Impossible d’émettre la tonalité (erreur 0x%08lX).",
    "Ton konnte nicht abgespielt werden (Fehler 0x%08lX).",
    "Impossibile riprodurre il tono (errore 0x%08lX).")
TX(T_SONIDO_SONANDO,    "Sonando…", "Playing…",
    "Lecture en cours…",
    "Wiedergabe läuft…",
    "Riproduzione in corso…")
TX(T_NOTA_VOLUMENES,    "Volumen de música, voces y efectos por separado: no se puede. El juego los mezcla en su chip de sonido (emulado) antes de que lleguen al PC.",
                        "Separate music, voice and effects volume: not possible. The game mixes them in its (emulated) sound chip before they reach the PC.",
    "Le jeu mixe la musique, les voix et les effets sur sa puce audio émulée avant leur transmission au PC. Leurs volumes ne peuvent pas être réglés séparément.",
    "Das Spiel mischt Musik, Stimmen und Effekte im emulierten Soundchip, bevor sie den PC erreichen. Ihre Lautstärke lässt sich nicht getrennt einstellen.",
    "Il gioco miscela musica, voci ed effetti nel chip audio emulato prima che raggiungano il PC. I volumi non si possono regolare separatamente.")

/* ---- Controles ---- */
TX(T_SEC_MANDO,         "Mando", "Controller",
    "Manette",
    "Controller",
    "Controller")
TX(T_SEC_RATON,         "Ratón", "Mouse",
    "Souris",
    "Maus",
    "Mouse")
TX(T_SEC_TECLAS,        "Teclas", "Keys",
    "Touches",
    "Tasten",
    "Tasti")
TX(T_PROBAR_MANDO,      "Probar mando", "Test controller",
    "Tester la manette",
    "Controller testen",
    "Prova controller")
TX(T_PARAR_MANDO,       "Parar la prueba", "Stop the test",
    "Arrêter le test",
    "Test beenden",
    "Interrompi la prova")
TX(T_PROBAR_MANDO_AYUDA,"Solo lee el mando: no vibra ni cambia nada. Solo con el juego cerrado.", "Only reads the controller: no rumble, nothing changes. Only with the game closed.",
    "Lit uniquement l’état de la manette, sans vibrations ni modifications. Le jeu doit être fermé.",
    "Liest nur den Controllerstatus aus, ohne Vibration oder Änderungen. Das Spiel muss geschlossen sein.",
    "Legge soltanto lo stato del controller, senza vibrazioni né modifiche. Il gioco deve essere chiuso.")
TX(T_MANDO_NINGUNO,     "No veo ningún mando conectado.", "No controller connected.",
    "Aucune manette connectée.",
    "Kein Controller verbunden.",
    "Nessun controller collegato.")
TX(T_MANDO_JUEGO,       "Cierra el juego para probar el mando.", "Close the game to test the controller.",
    "Fermez le jeu pour tester la manette.",
    "Schließe das Spiel, um den Controller zu testen.",
    "Chiudi il gioco per provare il controller.")
TX(T_MANDO_XINPUT,      "Mando %d: stick izq. %+6d %+6d · stick der. %+6d %+6d · gatillos %3d %3d · botones: %ls",
                        "Pad %d: left stick %+6d %+6d · right stick %+6d %+6d · triggers %3d %3d · buttons: %ls",
    "Manette %d : stick gauche %+6d %+6d · stick droit %+6d %+6d · gâchettes %3d %3d · boutons : %ls",
    "Controller %d: linker Stick %+6d %+6d · rechter Stick %+6d %+6d · Trigger %3d %3d · Tasten: %ls",
    "Controller %d: levetta sinistra %+6d %+6d · levetta destra %+6d %+6d · grilletti %3d %3d · pulsanti: %ls")
TX(T_MANDO_JOY,         "Mando no XInput %d: X %5lu Y %5lu Z %5lu R %5lu · botones %08lX", "Non-XInput pad %d: X %5lu Y %5lu Z %5lu R %5lu · buttons %08lX",
    "Manette non XInput %d : X %5lu Y %5lu Z %5lu R %5lu · boutons %08lX",
    "Controller ohne XInput %d: X %5lu Y %5lu Z %5lu R %5lu · Tasten %08lX",
    "Controller senza XInput %d: X %5lu Y %5lu Z %5lu R %5lu · pulsanti %08lX")
TX(T_MKB_INI,           "Hay un mkb.ini en %ls. El juego lo lee después de estos ajustes y le gana: lo que cambies aquí del teclado y el ratón puede no notarse. Bórralo o cámbiale el nombre para usar esta página.",
                        "There is an mkb.ini in %ls. The game reads it after these settings and it wins: what you change here for keyboard and mouse may not apply. Delete or rename it to use this page.",
    "Un fichier mkb.ini se trouve dans %ls. Le jeu le lit en dernier et lui donne la priorité. Les réglages de cette page pour le clavier et la souris peuvent donc être ignorés. Supprimez ou renommez ce fichier pour utiliser cette page.",
    "In %ls liegt eine mkb.ini. Das Spiel liest sie zuletzt und gibt ihr Vorrang. Änderungen an Tastatur und Maus auf dieser Seite können daher wirkungslos bleiben. Lösche die Datei oder benenne sie um, um diese Seite zu verwenden.",
    "In %ls c’è un file mkb.ini. Il gioco lo legge per ultimo e gli dà la precedenza. Le modifiche a tastiera e mouse in questa pagina potrebbero non avere effetto. Elimina o rinomina il file per usare questa pagina.")
TX(T_NOTA_TECLAS,       "F7 (menú), F9, F11 y F12 están reservadas. Los botones del ratón también se pueden asignar; por defecto: izquierdo = gatillo derecho, derecho = gatillo izquierdo, central o rueda = Y, laterales = blanco y negro. En partida, F7, Ctrl+Mayús+M o Back+Start (Tab+Intro) durante 1 s abre este menú.",
                        "F7 (menu), F9, F11 and F12 are reserved. Mouse buttons can be assigned too; by default: left = right trigger, right = left trigger, middle or wheel = Y, side buttons = white and black. In game, F7, Ctrl+Shift+M or Back+Start (Tab+Enter) held for 1 s opens this menu.",
    "F7 (menu), F9, F11 et F12 sont réservées. Les boutons de la souris peuvent aussi être attribués ; par défaut : gauche = gâchette droite, droit = gâchette gauche, milieu ou molette = Y, latéraux = blanc et noir. En jeu, F7, Ctrl+Maj+M ou Back+Start (Tab+Entrée) maintenus 1 s ouvrent ce menu.",
    "F7 (Menü), F9, F11 und F12 sind reserviert. Auch die Maustasten lassen sich belegen; Standard: links = rechter Trigger, rechts = linker Trigger, Mitte oder Rad = Y, Seitentasten = Weiß und Schwarz. Im Spiel öffnet F7, Strg+Umschalt+M oder Back+Start (Tab+Eingabe) 1 s lang gedrückt dieses Menü.",
    "F7 (menu), F9, F11 e F12 sono riservati. Anche i pulsanti del mouse si possono assegnare; predefiniti: sinistro = grilletto destro, destro = grilletto sinistro, centrale o rotellina = Y, laterali = bianco e nero. In gioco, F7, Ctrl+Maiusc+M o Back+Start (Tab+Invio) tenuti per 1 s aprono questo menu.")

/* ---- Idioma ---- */
TX(T_SEC_EDICIONES,     "Ediciones del juego", "Game editions",
    "Éditions du jeu",
    "Spieleditionen",
    "Edizioni del gioco")
TX(T_NOTA_EDICIONES, "Para jugar en castellano, francés, alemán o italiano, importa la ISO de ese país y la de EE. UU. En esta página puedes elegir la edición.", "To play in Spanish, French, German or Italian, import that country’s ISO and the USA one. You can choose the edition on this page.",
    "Pour jouer en espagnol, français, allemand ou italien, importez l’ISO de ce pays et celle des États-Unis. Cette page permet de choisir l’édition.",
    "Um auf Spanisch, Französisch, Deutsch oder Italienisch zu spielen, importiere die ISO des jeweiligen Landes und die US-ISO. Auf dieser Seite kannst du die Edition auswählen.",
    "Per giocare in spagnolo, francese, tedesco o italiano, importa la ISO di quel paese e quella degli Stati Uniti. Da questa pagina puoi scegliere l’edizione.")
TX(T_ED_FALTA_BASE,    "Falta importar la edición de EE. UU.", "Import the USA edition first",
    "Importez d’abord l’édition américaine",
    "Importiere zuerst die US-Fassung",
    "Importa prima l’edizione USA")
TX(T_COL_IDIOMA,        "Idioma", "Language",
    "Langue",
    "Sprache",
    "Lingua")
TX(T_COL_FIRMA,         "Firma", "Signature",
    "Signature",
    "Signatur",
    "Firma")
TX(T_COL_ESTADO,        "Estado", "Status",
    "État",
    "Status",
    "Stato")
TX(T_COL_CARPETA,       "Archivos", "Files",
    "Fichiers",
    "Dateien",
    "File")
TX(T_ED_LISTA,          "Lista para jugar", "Ready to play",
    "Prête à jouer",
    "Spielbereit",
    "Pronta per giocare")
TX(T_ED_FALTA,          "Falta compilar la edición PAL", "The PAL edition is not built yet",
    "L’édition PAL reste à compiler",
    "Die PAL-Edition muss noch kompiliert werden",
    "L’edizione PAL deve ancora essere compilata")
TX(T_ED_CARPETA_SI,     "importada (%ls)", "imported (%ls)",
    "importée (%ls)",
    "importiert (%ls)",
    "importata (%ls)")
TX(T_ED_CARPETA_NO,     "no importada", "not imported",
    "non importée",
    "nicht importiert",
    "non importata")
TX(T_IMPORTAR,          "Importar ISO…", "Import ISO…",
    "Importer une ISO…",
    "ISO importieren…",
    "Importa ISO…")
TX(T_IMPORTAR_AYUDA,    "Copia los archivos de tu propia ISO a private\\game\\<edición>. La ISO solo se lee. La edición se reconoce por la firma del default.xbe; una ISO desconocida se rechaza, y nunca se sobrescribe una carpeta que ya tenga archivos.",
                        "Copies the files of your own ISO to private\\game\\<edition>. The ISO is only read. The edition is recognised by the default.xbe signature; an unknown ISO is refused, and a folder that already has files is never overwritten.",
    "Copie les fichiers de votre propre ISO dans private\\game\\<édition>. L’ISO est ouverte en lecture seule. La signature de default.xbe identifie l’édition. Les ISO inconnues sont refusées et les dossiers contenant déjà des fichiers sont conservés.",
    "Kopiert die Dateien deiner eigenen ISO nach private\\game\\<Edition>. Die ISO wird nur gelesen. Die Signatur von default.xbe bestimmt die Edition. Unbekannte ISOs werden abgelehnt und Ordner mit vorhandenen Dateien bleiben erhalten.",
    "Copia i file della tua ISO in private\\game\\<edizione>. La ISO viene aperta in sola lettura. La firma di default.xbe identifica l’edizione. Le ISO sconosciute vengono rifiutate e le cartelle che contengono già file vengono conservate.")
TX(T_IMP_LEYENDO,       "Leyendo la ISO…", "Reading the ISO…",
    "Lecture de l’ISO…",
    "ISO wird gelesen…",
    "Lettura della ISO…")
TX(T_IMP_COPIANDO,      "Copiando %d de %d (%ls)…", "Copying %d of %d (%ls)…",
    "Copie de %d sur %d (%ls)…",
    "Kopiere %d von %d (%ls)…",
    "Copia di %d su %d (%ls)…")
TX(T_IMP_VERIFICANDO,   "Comprobando lo copiado…", "Checking the copy…",
    "Vérification de la copie…",
    "Kopie wird geprüft…",
    "Verifica della copia…")
TX(T_IMP_OK,            "Importada la edición %ls: %d archivos en %ls.", "Imported the %ls edition: %d files in %ls.",
    "Édition %ls importée : %d fichiers dans %ls.",
    "Edition %ls importiert: %d Dateien in %ls.",
    "Edizione %ls importata: %d file in %ls.")
TX(T_IMP_ERR,           "No se importó: %ls", "Not imported: %ls",
    "Échec de l’importation : %ls",
    "Import fehlgeschlagen: %ls",
    "Importazione non riuscita: %ls")
TX(T_E_ABRIR,           "no puedo abrir la ISO", "cannot open the ISO",
    "impossible d’ouvrir l’ISO",
    "ISO konnte nicht geöffnet werden",
    "impossibile aprire la ISO")
TX(T_E_NO_XDVDFS,       "no es una imagen de disco de Xbox (no hay sistema de archivos XDVDFS)", "not an Xbox disc image (no XDVDFS file system)",
    "image disque Xbox invalide (système de fichiers XDVDFS absent)",
    "kein Xbox-Datenträgerabbild (XDVDFS-Dateisystem fehlt)",
    "immagine disco Xbox non valida (file system XDVDFS mancante)")
TX(T_E_SIN_XBE,         "la ISO no tiene default.xbe", "the ISO has no default.xbe",
    "default.xbe absent de l’ISO",
    "default.xbe fehlt in der ISO",
    "default.xbe mancante nella ISO")
TX(T_E_DESCONOCIDA,     "la firma del default.xbe no es de ninguna edición conocida de Obi-Wan", "the default.xbe signature matches no known edition of Obi-Wan",
    "la signature de default.xbe ne correspond à aucune édition connue d’Obi-Wan",
    "die Signatur von default.xbe passt zu keiner bekannten Obi-Wan-Edition",
    "la firma di default.xbe non corrisponde a nessuna edizione nota di Obi-Wan")
TX(T_E_YA_IMPORTADA,    "esa edición ya está importada en %ls (tiene EXTRACCION.json)", "that edition is already imported in %ls (it has EXTRACCION.json)",
    "cette édition est déjà importée dans %ls (EXTRACCION.json présent)",
    "diese Edition wurde bereits nach %ls importiert (EXTRACCION.json vorhanden)",
    "questa edizione è già stata importata in %ls (EXTRACCION.json presente)")
TX(T_E_DESTINO,         "la carpeta de destino ya tiene archivos (%ls): no sobrescribo nada", "the destination folder already has files (%ls): nothing is overwritten",
    "le dossier de destination contient déjà des fichiers (%ls) et sera conservé tel quel",
    "der Zielordner enthält bereits Dateien (%ls) und bleibt unverändert",
    "la cartella di destinazione contiene già file (%ls) e verrà conservata così com’è")
TX(T_E_TEMPORAL,        "quedó una importación a medias en %ls: bórrala o muévela antes de repetir", "a half-done import is left in %ls: delete or move it before retrying",
    "une importation incomplète subsiste dans %ls. Supprimez-la ou déplacez-la avant de réessayer",
    "in %ls ist ein unvollständiger Import zurückgeblieben. Lösche oder verschiebe ihn vor dem nächsten Versuch",
    "in %ls è rimasta un’importazione incompleta. Eliminala o spostala prima di riprovare")
TX(T_E_ESPACIO,         "no hay sitio: hacen falta %.1f GB y hay %.1f GB libres", "not enough space: %.1f GB needed, %.1f GB free",
    "espace insuffisant : %.1f Go requis, %.1f Go libres",
    "zu wenig Speicherplatz: %.1f GB benötigt, %.1f GB frei",
    "spazio insufficiente: servono %.1f GB, liberi %.1f GB")
TX(T_E_LECTURA,         "error leyendo la ISO", "error reading the ISO",
    "erreur de lecture de l’ISO",
    "Fehler beim Lesen der ISO",
    "errore di lettura della ISO")
TX(T_E_ESCRITURA,       "error escribiendo %ls (error %lu)", "error writing %ls (error %lu)",
    "impossible d’écrire dans %ls (erreur %lu)",
    "Schreibfehler in %ls (Fehler %lu)",
    "errore di scrittura in %ls (errore %lu)")
TX(T_E_ISO_CAMBIO,      "la ISO cambió mientras la leía", "the ISO changed while it was being read",
    "l’ISO a changé pendant la lecture",
    "die ISO hat sich während des Lesens geändert",
    "la ISO è cambiata durante la lettura")
TX(T_E_ESTRUCTURA,      "la ISO tiene una estructura rara (%ls)", "the ISO has an odd structure (%ls)",
    "l’ISO a une structure inhabituelle (%ls)",
    "die ISO hat eine ungewöhnliche Struktur (%ls)",
    "la ISO ha una struttura insolita (%ls)")
TX(T_E_VERIF,           "lo copiado no coincide con la ISO", "the copy does not match the ISO",
    "la copie ne correspond pas à l’ISO",
    "die Kopie stimmt nicht mit der ISO überein",
    "la copia non corrisponde alla ISO")
TX(T_FILTRO_ISO,        "Imagen de disco (*.iso)", "Disc image (*.iso)",
    "Image disque (*.iso)",
    "Datenträgerabbild (*.iso)",
    "Immagine disco (*.iso)")
TX(T_FILTRO_ZIP,        "Archivo zip (*.zip)", "Zip file (*.zip)",
    "Archive ZIP (*.zip)",
    "ZIP-Archiv (*.zip)",
    "Archivio ZIP (*.zip)")

/* ---- Herramientas ---- */
TX(T_SEC_CARPETAS,      "Carpetas", "Folders",
    "Dossiers",
    "Ordner",
    "Cartelle")
TX(T_ABRIR_PARTIDAS,    "Abrir carpeta de partidas", "Open saves folder",
    "Ouvrir le dossier des sauvegardes",
    "Spielstandordner öffnen",
    "Apri cartella dei salvataggi")
TX(T_ABRIR_JUEGO,       "Abrir carpeta del juego", "Open game folder",
    "Ouvrir le dossier du jeu",
    "Spielordner öffnen",
    "Apri cartella del gioco")
TX(T_SEC_COPIAS,        "Copias de las partidas", "Save backups",
    "Copies des sauvegardes",
    "Sicherungskopien der Spielstände",
    "Copie di sicurezza dei salvataggi")
TX(T_COPIAR,            "Hacer copia ahora", "Back up now",
    "Créer une copie maintenant",
    "Jetzt sichern",
    "Crea una copia")
TX(T_RESTAURAR,         "Restaurar la copia elegida", "Restore the chosen backup",
    "Restaurer la copie choisie",
    "Gewählte Sicherung wiederherstellen",
    "Ripristina la copia selezionata")
TX(T_COPIAS_AYUDA,      "Las copias van a %ls, con la fecha. Restaurar primero hace otra copia de lo que hay: nunca se borra nada.",
                        "Backups go to %ls, dated. Restoring first backs up what is there: nothing is ever deleted.",
    "Les copies sont datées et placées dans %ls. La restauration crée d’abord une copie des sauvegardes actuelles. Aucun fichier n’est supprimé.",
    "Datierte Sicherungen landen in %ls. Vor der Wiederherstellung werden die aktuellen Spielstände gesichert. Es werden keine Dateien gelöscht.",
    "Le copie sono datate e salvate in %ls. Prima del ripristino viene creata una copia dei salvataggi attuali. Nessun file viene eliminato.")
TX(T_COPIA_OK,          "Copia hecha: %ls (%d archivos).", "Backup done: %ls (%d files).",
    "Copie créée : %ls (%d fichiers).",
    "Sicherung erstellt: %ls (%d Dateien).",
    "Copia creata: %ls (%d file).")
TX(T_COPIA_ERR,         "No pude hacer la copia (error %lu).", "Could not make the backup (error %lu).",
    "Impossible de créer la copie (erreur %lu).",
    "Sicherung konnte nicht erstellt werden (Fehler %lu).",
    "Impossibile creare la copia (errore %lu).")
TX(T_COPIA_NADA,        "No hay partidas que copiar.", "There are no saves to back up.",
    "Aucune sauvegarde à copier.",
    "Keine Spielstände zum Sichern vorhanden.",
    "Nessun salvataggio da copiare.")
TX(T_SIN_COPIAS,        "(no hay copias)", "(no backups)",
    "(aucune copie)",
    "(keine Sicherung)",
    "(nessuna copia)")
TX(T_PREG_RESTAURAR,    "¿Restaurar la copia «%ls»? Antes se copian las partidas actuales.", "Restore the backup “%ls”? The current saves are backed up first.",
    "Restaurer la copie « %ls » ? Les sauvegardes actuelles sont d’abord copiées.",
    "Sicherung „%ls“ wiederherstellen? Die aktuellen Spielstände werden zuerst gesichert.",
    "Ripristinare la copia «%ls»? Prima verrà creata una copia dei salvataggi attuali.")
TX(T_RESTAURADO,        "Restaurada «%ls». Las partidas que había están en «%ls».", "Restored “%ls”. The previous saves are in “%ls”.",
    "Copie « %ls » restaurée. Les sauvegardes précédentes se trouvent dans « %ls ».",
    "„%ls“ wiederhergestellt. Die vorherigen Spielstände liegen in „%ls“.",
    "Ripristinata «%ls». I salvataggi precedenti si trovano in «%ls».")
TX(T_SEC_MEDIR,         "Medir", "Measure",
    "Mesures",
    "Messung",
    "Misurazione")
TX(T_MEDIR_TODO,        "Medir todo", "Measure everything",
    "Tout mesurer",
    "Alles messen",
    "Misura tutto")
TX(T_MEDIR_AYUDA, "El script «MEDIR TODO - Obi-Wan 11.bat» arranca el juego con medidas y reúne los registros, las capturas y el audio guardado al terminar.", "The “MEDIR TODO - Obi-Wan 11.bat” script starts the game with measurements and collects logs, captures and saved audio when it finishes.",
    "Le script « MEDIR TODO - Obi-Wan 11.bat » lance le jeu avec les mesures actives et rassemble les journaux, les captures et l’audio enregistré à la fin.",
    "Das Skript „MEDIR TODO - Obi-Wan 11.bat“ startet das Spiel mit aktiver Messung und sammelt danach Protokolle, Aufnahmen und gespeichertes Audio.",
    "Lo script «MEDIR TODO - Obi-Wan 11.bat» avvia il gioco con le misurazioni attive e alla fine raccoglie registri, catture e audio salvato.")
TX(T_SEC_DIAG,          "Diagnóstico", "Diagnostics",
    "Diagnostic",
    "Diagnose",
    "Diagnostica")
TX(T_EXPORTAR_DIAG,     "Exportar diagnóstico (.zip)…", "Export diagnostics (.zip)…",
    "Exporter le diagnostic (.zip)…",
    "Diagnose exportieren (.zip)…",
    "Esporta diagnostica (.zip)…")
TX(T_DIAG_AYUDA,        "Junta el estado del juego, obiwan.ini y los 3 últimos logs en un zip para pedir ayuda. Quita tu nombre de usuario y el nombre del equipo.",
                        "Puts the game status, obiwan.ini and the last 3 logs in a zip to ask for help. Your user name and computer name are removed.",
    "Regroupe l’état du jeu, obiwan.ini et les trois derniers journaux dans une archive ZIP pour demander de l’aide. Votre nom d’utilisateur et celui de l’ordinateur sont retirés.",
    "Packt den Spielstatus, obiwan.ini und die letzten drei Protokolle als ZIP für Supportanfragen. Benutzer- und Computername werden entfernt.",
    "Raccoglie lo stato del gioco, obiwan.ini e gli ultimi tre registri in un archivio ZIP per chiedere aiuto. Rimuove il nome utente e quello del computer.")
TX(T_DIAG_OK,           "Diagnóstico guardado en %ls (%d archivos).", "Diagnostics saved to %ls (%d files).",
    "Diagnostic enregistré dans %ls (%d fichiers).",
    "Diagnose gespeichert in %ls (%d Dateien).",
    "Diagnostica salvata in %ls (%d file).")
TX(T_DIAG_ERR,          "No pude escribir el zip (error %lu).", "Could not write the zip (error %lu).",
    "Impossible d’écrire l’archive ZIP (erreur %lu).",
    "ZIP-Archiv konnte nicht geschrieben werden (Fehler %lu).",
    "Impossibile scrivere l’archivio ZIP (errore %lu).")
TX(T_SEC_VERIF,         "Archivos del juego", "Game files",
    "Fichiers du jeu",
    "Spieldateien",
    "File del gioco")
TX(T_VERIFICAR,         "Verificar archivos del juego", "Verify game files",
    "Vérifier les fichiers du jeu",
    "Spieldateien prüfen",
    "Verifica i file del gioco")
TX(T_VERIF_AYUDA,       "Calcula la firma de cada archivo y la compara con EXTRACCION.json. Tarda unos minutos y no cambia nada.",
                        "Computes the signature of every file and compares it with EXTRACCION.json. It takes a few minutes and changes nothing.",
    "Calcule la signature de chaque fichier et la compare à EXTRACCION.json. Cela prend quelques minutes et ne modifie aucun fichier.",
    "Berechnet die Signatur jeder Datei und vergleicht sie mit EXTRACCION.json. Das dauert einige Minuten. Die Dateien bleiben unverändert.",
    "Calcola la firma di ogni file e la confronta con EXTRACCION.json. Richiede qualche minuto e lascia intatti i file.")
TX(T_VERIF_OK,          "Todo bien: %d archivos comprobados.", "All good: %d files checked.",
    "Tout est correct : %d fichiers vérifiés.",
    "Alles in Ordnung: %d Dateien geprüft.",
    "Tutto in ordine: %d file verificati.")
TX(T_VERIF_MAL,         "%d cambiados, %d que faltan y %d de más (lista en %ls).", "%d changed, %d missing and %d extra (list in %ls).",
    "%d modifiés, %d manquants et %d en trop (liste : %ls).",
    "%d geändert, %d fehlen und %d zusätzlich (Liste: %ls).",
    "%d modificati, %d mancanti e %d in più (elenco: %ls).")
TX(T_VERIF_PROGRESO,    "Comprobando %d de %d…", "Checking %d of %d…",
    "Vérification de %d sur %d…",
    "Prüfe %d von %d…",
    "Verifica di %d su %d…")
TX(T_VERIF_SIN,         "No hay EXTRACCION.json en la carpeta del juego: no hay con qué comparar.", "There is no EXTRACCION.json in the game folder: nothing to compare with.",
    "EXTRACCION.json est absent du dossier du jeu. La vérification est impossible.",
    "EXTRACCION.json fehlt im Spielordner. Die Prüfung ist nicht möglich.",
    "EXTRACCION.json manca nella cartella del gioco. Impossibile eseguire il confronto.")
TX(T_BORRAR_CACHE,      "Borrar caché de shaders", "Delete shader cache",
    "Vider le cache des shaders",
    "Shadercache löschen",
    "Elimina cache degli shader")
TX(T_CACHE_AYUDA,       "Manda la carpeta shadercache a la papelera (se puede recuperar). El juego la rehace; el primer arranque va algo más a tirones.",
                        "Sends the shadercache folder to the recycle bin (it can be recovered). The game rebuilds it; the first start stutters a bit more.",
    "Place le dossier shadercache dans la corbeille, d’où il peut être restauré. Le jeu le recrée et peut saccader un peu plus au premier lancement.",
    "Verschiebt den Ordner shadercache in den Papierkorb, aus dem er wiederhergestellt werden kann. Das Spiel erstellt den Cache neu und kann beim ersten Start etwas stärker ruckeln.",
    "Sposta la cartella shadercache nel Cestino, da cui si può recuperare. Il gioco la ricrea e al primo avvio può scattare un po’ di più.")
TX(T_CACHE_OK,          "Caché de shaders enviada a la papelera.", "Shader cache sent to the recycle bin.",
    "Cache des shaders placé dans la corbeille.",
    "Shadercache in den Papierkorb verschoben.",
    "Cache degli shader spostata nel Cestino.")
TX(T_CACHE_NO,          "No hay caché de shaders.", "There is no shader cache.",
    "Aucun cache des shaders.",
    "Kein Shadercache vorhanden.",
    "Nessuna cache degli shader.")
TX(T_CACHE_ERR,         "No pude mover la caché a la papelera (error %d).", "Could not move the cache to the recycle bin (error %d).",
    "Impossible de déplacer le cache dans la corbeille (erreur %d).",
    "Cache konnte nicht in den Papierkorb verschoben werden (Fehler %d).",
    "Impossibile spostare la cache nel Cestino (errore %d).")
TX(T_SEC_PERFILES,      "Perfiles", "Profiles",
    "Profils",
    "Profile",
    "Profili")
TX(T_PERFIL_NOMBRE,     "Nombre del perfil", "Profile name",
    "Nom du profil",
    "Profilname",
    "Nome del profilo")
TX(T_GUARDAR_PERFIL,    "Guardar como perfil", "Save as profile",
    "Enregistrer comme profil",
    "Als Profil speichern",
    "Salva come profilo")
TX(T_CARGAR_PERFIL,     "Cargar perfil", "Load profile",
    "Charger un profil",
    "Profil laden",
    "Carica profilo")
TX(T_PERFIL_NO_CARGADO, "No se pudo leer el perfil «%ls». Tus ajustes siguen activos.", "Could not read the profile “%ls”. Your current settings are still active.",
    "Impossible de lire le profil « %ls ». Vos paramètres actuels restent actifs.",
    "Profil „%ls“ konnte nicht gelesen werden. Deine aktuellen Einstellungen bleiben aktiv.",
    "Impossibile leggere il profilo «%ls». Le impostazioni attuali restano attive.")
#ifdef OBIWAN_FUSION
TX(T_PERFIL_AYUDA, "Guarda un perfil para conservar estos ajustes. Carga el perfil que quieras usar antes de jugar.", "Save a profile to keep these settings. Load the profile you want before playing.",
    "Enregistrez un profil pour conserver ces paramètres. Chargez le profil souhaité avant de jouer.",
    "Speichere diese Einstellungen in einem Profil. Lade vor dem Spielen das gewünschte Profil.",
    "Salva un profilo per conservare queste impostazioni. Carica quello desiderato prima di giocare.")
#else
TX(T_PERFIL_AYUDA, "Un perfil es una copia de estos ajustes en perfiles\\<nombre>.ini. «Jugar Obi-Wan.exe --perfil <nombre>» juega con él.", "A profile is a copy of these settings in perfiles\\<name>.ini. “Jugar Obi-Wan.exe --perfil <name>” plays with it.",
    "Un profil est une copie de ces paramètres dans perfiles\\<nom>.ini. Lancez « Jugar Obi-Wan.exe --perfil <nom> » pour l’utiliser.",
    "Ein Profil ist eine Kopie dieser Einstellungen in perfiles\\<Name>.ini. Starte „Jugar Obi-Wan.exe --perfil <Name>“, um damit zu spielen.",
    "Un profilo è una copia di queste impostazioni in perfiles\\<nome>.ini. Avvia «Jugar Obi-Wan.exe --perfil <nome>» per usarlo.")
#endif
TX(T_PERFIL_OK,         "Perfil guardado en %ls.", "Profile saved to %ls.",
    "Profil enregistré dans %ls.",
    "Profil in %ls gespeichert.",
    "Profilo salvato in %ls.")
TX(T_PERFIL_CARGADO,    "Perfil «%ls» cargado: pulsa Guardar para usarlo al jugar.", "Profile “%ls” loaded: press Save to use it when playing.",
    "Profil « %ls » chargé. Cliquez sur Enregistrer pour l’utiliser en jeu.",
    "Profil „%ls“ geladen. Klicke auf Speichern, um es im Spiel zu verwenden.",
    "Profilo «%ls» caricato. Premi Salva per usarlo in gioco.")
TX(T_PERFIL_MAL,        "Nombre no válido: solo letras, números, punto, guion y guion bajo.", "Invalid name: only letters, digits, dot, dash and underscore.",
    "Nom invalide : seuls les lettres, chiffres, points, tirets et tirets bas sont autorisés.",
    "Ungültiger Name: Erlaubt sind nur Buchstaben, Ziffern, Punkte, Binde- und Unterstriche.",
    "Nome non valido: sono ammessi solo lettere, cifre, punti, trattini e trattini bassi.")
TX(T_SIN_PERFILES,      "(no hay perfiles)", "(no profiles)",
    "(aucun profil)",
    "(keine Profile)",
    "(nessun profilo)")
TX(T_RESTABLECER,       "Restablecer todo", "Reset everything",
    "Tout réinitialiser",
    "Alles zurücksetzen",
    "Ripristina tutto")
TX(T_PREG_RESTABLECER,  "¿Volver todos los ajustes a los de por defecto? Antes se guarda una copia del obiwan.ini actual (obiwan.ini.bak-<fecha>).", "Return every setting to its default? A copy of the current obiwan.ini is kept first (obiwan.ini.bak-<date>).",
    "Rétablir tous les paramètres par défaut ? Une copie d’obiwan.ini sera d’abord enregistrée (obiwan.ini.bak-<date>).",
    "Alle Einstellungen auf Standard zurücksetzen? Zuerst wird eine Kopie der aktuellen obiwan.ini gespeichert (obiwan.ini.bak-<Datum>).",
    "Ripristinare tutte le impostazioni predefinite? Prima verrà salvata una copia di obiwan.ini (obiwan.ini.bak-<data>).")
TX(T_RESTABLECIDO,      "Ajustes por defecto guardados. El anterior está en %ls.", "Defaults saved. The previous file is in %ls.",
    "Valeurs par défaut enregistrées. L’ancien fichier se trouve dans %ls.",
    "Standardeinstellungen gespeichert. Die vorherige Datei liegt in %ls.",
    "Impostazioni predefinite salvate. Il file precedente si trova in %ls.")
TX(T_SEC_MANTENIMIENTO, "Mantenimiento", "Maintenance",
    "Maintenance",
    "Wartung",
    "Manutenzione")
TX(T_CIERRA_JUEGO,      "Cierra el juego antes de hacer esto.", "Close the game before doing this.",
    "Fermez le jeu avant de continuer.",
    "Schließe zuerst das Spiel.",
    "Chiudi il gioco prima di continuare.")

/* ---- Desarrollador ---- */
TX(T_DEV_AVISO,         "Estos interruptores son para medir y comparar. Pueden hacer que el juego vaya peor o no arranque. ¿Activar el modo desarrollador?",
                        "These switches are for measuring and comparing. They can make the game run worse or not start. Turn developer mode on?",
    "Ces options servent à mesurer et à comparer. Elles peuvent ralentir le jeu ou empêcher son lancement. Activer le mode développeur ?",
    "Diese Schalter dienen zum Messen und Vergleichen. Sie können das Spiel verlangsamen oder seinen Start verhindern. Entwicklermodus einschalten?",
    "Queste opzioni servono a misurare e confrontare. Possono rallentare il gioco o impedirne l’avvio. Attivare la modalità sviluppatore?")
TX(T_DEV_INACTIVO, "Activa el modo desarrollador en Avanzado / arreglos para aplicar los ajustes de prueba.", "Turn on Developer mode in Advanced / fixes to apply test settings.",
    "Activez le mode développeur dans Avancé / correctifs pour appliquer les réglages de test.",
    "Aktiviere unter Erweitert / Korrekturen den Entwicklermodus, um die Testeinstellungen anzuwenden.",
    "Attiva la modalità sviluppatore in Avanzate / correzioni per applicare le impostazioni di prova.")
TX(T_SEC_ARREGLOS, "Interruptores de prueba", "Test switches",
    "Options de test",
    "Testschalter",
    "Opzioni di prova")
TX(T_SEC_MEDIDAS,       "Medidas (apagadas por defecto)", "Measurements (off by default)",
    "Mesures (désactivées par défaut)",
    "Messungen (standardmäßig aus)",
    "Misurazioni (disattivate per impostazione predefinita)")
TX(T_SEC_OTROS,         "Otros", "Other",
    "Autres",
    "Sonstiges",
    "Altro")
TX(T_VER_ENTORNO,       "Ver qué pondría el lanzador", "Show what the launcher would set",
    "Afficher les paramètres du lanceur",
    "Launcher-Parameter anzeigen",
    "Mostra i parametri dell’avviatore")
TX(T_VER_ENTORNO_AYUDA, "El modo en seco muestra las variables y la orden que usaría con los ajustes actuales.", "Dry run shows the variables and command it would use with the current settings.",
    "La simulation affiche les variables et la commande que le lanceur utiliserait avec les paramètres actuels.",
    "Der Probelauf zeigt die Variablen und den Befehl, die der Launcher mit den aktuellen Einstellungen verwenden würde.",
    "La simulazione mostra le variabili e il comando che l’avviatore userebbe con le impostazioni attuali.")

/* ---- Créditos ---- */
TX(T_CREDITOS_AUTOR,    "Port de PC hecho por The128ReBits", "PC port made by The128ReBits",
    "Portage PC réalisé par The128ReBits", "PC-Portierung von The128ReBits", "Porting per PC realizzato da The128ReBits")
TX(T_CREDITOS_MODDB,    "ModDB", "ModDB", "ModDB", "ModDB", "ModDB")
TX(T_CREDITOS_YOUTUBE,  "YouTube", "YouTube", "YouTube", "YouTube", "YouTube")
TX(T_CREDITOS_INSTAGRAM, "Instagram", "Instagram", "Instagram", "Instagram", "Instagram")
TX(T_CREDITOS_KOFI,    "Ko-fi", "Ko-fi", "Ko-fi", "Ko-fi", "Ko-fi")
TX(T_CREDITOS_PATREON,  "Patreon", "Patreon", "Patreon", "Patreon", "Patreon")
TX(T_CREDITOS_FUENTES,  "Código y autores", "Source and authors", "Code et auteurs", "Quellcode und Autoren", "Codice e autori")
TX(T_CREDITOS_TEXTO,    "Port de PC de Star Wars: Obi-Wan (Xbox, 2001) por recompilación estática del ejecutable original. Necesitas tu propia copia del juego: aquí no hay datos del juego.\r\n\r\n"
                        "Piezas y licencias (el texto completo de cada una está debajo):\r\n"
                        "· soltros, proyecto original de Obi-Wan (GPL-3.0).\r\n"
                        "· sp00nz y colaboradores de xboxrecomp, traductor a C y runtime de Xbox (MIT).\r\n"
                        "· Gumpolas y colaboradores de TooTawersRecomp, renderer D3D11 (MIT).\r\n"
                        "· goodthanksdev, Star Wars: Obi Comp, idea del campo de visión panorámico.\r\n"
                        "· Partes de xemu (sonido MCPX APU y registros NV2A): LGPL-2.1 o posterior. Autores en NOTICE: espes, Jannik Vogel y Matt Borgerson.\r\n"
                        "· SDL2 (mandos): licencia zlib.\r\n"
                        "· Port, lanzador, configurador e instalador: The128ReBits, desarrollados con ayuda de IA (Claude y Codex).",
                        "PC port of Star Wars: Obi-Wan (Xbox, 2001) by static recompilation of the original executable. You need your own copy of the game: no game data is included.\r\n\r\n"
                        "Parts and licences (each full text is below):\r\n"
                        "· soltros, original Obi-Wan title project (GPL-3.0).\r\n"
                        "· sp00nz and xboxrecomp contributors, C recompiler and Xbox runtime (MIT).\r\n"
                        "· Gumpolas and TooTawersRecomp contributors, D3D11 renderer (MIT).\r\n"
                        "· goodthanksdev, Star Wars: Obi Comp, widescreen field-of-view idea.\r\n"
                        "· Parts of xemu (MCPX APU sound and NV2A registers): LGPL-2.1 or later. Authors in NOTICE: espes, Jannik Vogel and Matt Borgerson.\r\n"
                        "· SDL2 (controllers): zlib licence.\r\n"
                        "· Port, launcher, configurator and installer: The128ReBits, developed with AI assistance (Claude and Codex).",
    "Portage PC de Star Wars: Obi-Wan (Xbox, 2001) par recompilation statique de l’exécutable d’origine. Vous devez disposer de votre propre copie du jeu. Aucune donnée du jeu n’est fournie.\r\n"
    "\r\n"
    "Composants et licences (les textes intégraux figurent ci-dessous) :\r\n"
    "· soltros, projet Obi-Wan d’origine (GPL-3.0).\r\n"
    "· sp00nz et les contributeurs de xboxrecomp, recompilateur C et environnement Xbox (MIT).\r\n"
    "· Gumpolas et les contributeurs de TooTawersRecomp, moteur de rendu D3D11 (MIT).\r\n"
    "· goodthanksdev, Star Wars: Obi Comp, idée du champ de vision panoramique.\r\n"
    "· Éléments de xemu (son MCPX APU et registres NV2A) : LGPL-2.1 ou ultérieure. Auteurs indiqués dans NOTICE : espes, Jannik Vogel et Matt Borgerson.\r\n"
    "· SDL2 (manettes) : licence zlib.\r\n"
    "· Portage, lanceur, outil de configuration et installateur : The128ReBits, développés avec l’aide de l’IA (Claude et Codex).",
    "PC-Portierung von Star Wars: Obi-Wan (Xbox, 2001) durch statische Neukompilierung der Originalprogrammdatei. Du brauchst eine eigene Kopie des Spiels. Spieldaten sind nicht enthalten.\r\n"
    "\r\n"
    "Komponenten und Lizenzen (vollständige Texte siehe unten):\r\n"
    "· soltros, ursprüngliches Obi-Wan-Projekt (GPL-3.0).\r\n"
    "· sp00nz und Mitwirkende von xboxrecomp, C-Recompiler und Xbox-Laufzeitumgebung (MIT).\r\n"
    "· Gumpolas und Mitwirkende von TooTawersRecomp, D3D11-Renderer (MIT).\r\n"
    "· goodthanksdev, Star Wars: Obi Comp, Idee für das Breitbild-Sichtfeld.\r\n"
    "· Teile von xemu (MCPX-APU-Audio und NV2A-Register): LGPL-2.1 oder neuer. Autoren in NOTICE: espes, Jannik Vogel und Matt Borgerson.\r\n"
    "· SDL2 (Controller): zlib-Lizenz.\r\n"
    "· Portierung, Launcher, Konfigurationsprogramm und Installationsprogramm: The128ReBits, mit KI-Unterstützung entwickelt (Claude und Codex).",
    "Porting per PC di Star Wars: Obi-Wan (Xbox, 2001) ottenuto tramite ricompilazione statica dell’eseguibile originale. Serve una copia del gioco di tua proprietà. I dati del gioco non sono inclusi.\r\n"
    "\r\n"
    "Componenti e licenze (i testi integrali sono riportati sotto):\r\n"
    "· soltros, progetto originale di Obi-Wan (GPL-3.0).\r\n"
    "· sp00nz e i contributori di xboxrecomp, ricompilatore C e ambiente Xbox (MIT).\r\n"
    "· Gumpolas e i contributori di TooTawersRecomp, renderer D3D11 (MIT).\r\n"
    "· goodthanksdev, Star Wars: Obi Comp, idea del campo visivo panoramico.\r\n"
    "· Parti di xemu (audio MCPX APU e registri NV2A): LGPL-2.1 o successiva. Autori in NOTICE: espes, Jannik Vogel e Matt Borgerson.\r\n"
    "· SDL2 (controller): licenza zlib.\r\n"
    "· Porting, avviatore, strumento di configurazione e programma di installazione: The128ReBits, sviluppati con l’aiuto dell’IA (Claude e Codex).")
TX(T_MARCAS,            "Star Wars, Obi-Wan y los nombres relacionados son marcas de sus dueños (Lucasfilm Ltd.). Este port no está hecho, afiliado ni respaldado por ellos.",
                        "Star Wars, Obi-Wan and related names are trademarks of their owners (Lucasfilm Ltd.). This port is not made, affiliated with or endorsed by them.",
    "Star Wars, Obi-Wan et les noms associés sont des marques de leurs propriétaires (Lucasfilm Ltd.). Ce portage est indépendant de ces propriétaires et n’a pas reçu leur agrément.",
    "Star Wars, Obi-Wan und verwandte Namen sind Marken ihrer jeweiligen Inhaber (Lucasfilm Ltd.). Diese Portierung ist unabhängig von den Markeninhabern und wird von ihnen nicht unterstützt.",
    "Star Wars, Obi-Wan e i nomi correlati sono marchi dei rispettivi titolari (Lucasfilm Ltd.). Questo porting è indipendente dai titolari e non è approvato da loro.")
TX(T_LICENCIA,          "Licencia", "Licence",
    "Licence",
    "Lizenz",
    "Licenza")
TX(T_AJ_FPS_NOMBRE,     "Contador de FPS en pantalla", "On-screen FPS counter",
    "Compteur d’images par seconde à l’écran",
    "Bildratenanzeige auf dem Bildschirm",
    "Contatore FPS sullo schermo")
TX(T_AJ_FPS_AYUDA,      "Muestra en una esquina las imágenes por segundo y el fotograma más largo de cada medio segundo. No cambia el juego.",
                        "Shows the frames per second and the longest frame of each half second in a corner. It does not change the game.",
    "Affiche dans un coin les images par seconde et l’image la plus longue de chaque demi-seconde. Le jeu n’est pas modifié.",
    "Zeigt in einer Ecke die Bilder pro Sekunde und das längste Bild jeder halben Sekunde an. Das Spiel bleibt unverändert.",
    "Mostra in un angolo i fotogrammi al secondo e il fotogramma più lungo di ogni mezzo secondo. Il gioco non viene modificato.")
TX(T_AJ_FPS_OPCS,       "No;Arriba a la izquierda;Arriba a la derecha", "No;Top left;Top right",
    "Non;En haut à gauche;En haut à droite",
    "Nein;Oben links;Oben rechts",
    "No;In alto a sinistra;In alto a destra")
TX(T_AJ_CONTACTO_NOMBRE, "Oclusión ambiental", "Ambient occlusion",
    "Occlusion ambiante",
    "Umgebungsverdeckung",
    "Occlusione ambientale")
TX(T_AJ_CONTACTO_AYUDA, "Oscurece los rincones y el suelo donde se apoyan los objetos y los personajes. El juego original no lo tiene. Usa la tarjeta gráfica.",
                        "Darkens corners and the ground where objects and characters rest. The original game does not have it. Uses the graphics card.",
    "Assombrit les recoins et le sol sous les objets et les personnages. Cet effet n’existe pas dans le jeu d’origine. Il utilise la carte graphique.",
    "Dunkelt Ecken und den Boden unter Gegenständen und Figuren ab. Das Originalspiel hat diesen Effekt nicht. Er nutzt die Grafikkarte.",
    "Scurisce gli angoli e il terreno sotto gli oggetti e i personaggi. Il gioco originale non ha questo effetto. Usa la scheda grafica.")
TX(T_AJ_CONTACTO_OPCS,  "No;Suave;Media;Fuerte", "No;Soft;Medium;Strong",
    "Non;Légère;Moyenne;Forte",
    "Nein;Leicht;Mittel;Stark",
    "No;Leggera;Media;Forte")
TX(T_AJ_RESPLANDOR_NOMBRE, "Resplandor de las luces", "Light glow",
    "Halo des lumières",
    "Lichtschein",
    "Bagliore delle luci")
TX(T_AJ_RESPLANDOR_AYUDA, "Las zonas muy brillantes, como los sables y las lámparas, desprenden un halo de luz. El juego original no lo tiene. Usa la tarjeta gráfica.",
                        "Very bright areas, such as lightsabers and lamps, give off a halo of light. The original game does not have it. Uses the graphics card.",
    "Les zones très lumineuses, comme les sabres laser et les lampes, diffusent un halo de lumière. Cet effet n’existe pas dans le jeu d’origine. Il utilise la carte graphique.",
    "Sehr helle Bereiche wie Lichtschwerter und Lampen erhalten einen Lichtschein. Das Originalspiel hat diesen Effekt nicht. Er nutzt die Grafikkarte.",
    "Le zone molto luminose, come le spade laser e le lampade, emanano un alone di luce. Il gioco originale non ha questo effetto. Usa la scheda grafica.")
TX(T_AJ_RESPLANDOR_OPCS, "No;Suave;Medio;Fuerte", "No;Soft;Medium;Strong",
    "Non;Léger;Moyen;Fort",
    "Nein;Leicht;Mittel;Stark",
    "No;Leggero;Medio;Forte")
TX(T_AJ_REBOTE_NOMBRE, "Luz de sables y fuegos", "Light from sabers and fires",
    "Lumière des sabres et des feux",
    "Licht von Schwertern und Feuer",
    "Luce di spade e fuochi")
TX(T_AJ_REBOTE_AYUDA, "Los sables, los fuegos y las explosiones iluminan de su color el suelo, las paredes y los personajes cercanos. El juego original no lo tiene. Usa la tarjeta gráfica.",
                        "Lightsabers, fires and explosions light the ground, walls and characters near them in their own colour. The original game does not have it. Uses the graphics card.",
    "Les sabres laser, les feux et les explosions éclairent de leur couleur le sol, les murs et les personnages proches. Cet effet n’existe pas dans le jeu d’origine. Il utilise la carte graphique.",
    "Lichtschwerter, Feuer und Explosionen beleuchten Boden, Wände und Figuren in ihrer Nähe in ihrer eigenen Farbe. Das Originalspiel hat diesen Effekt nicht. Er nutzt die Grafikkarte.",
    "Le spade laser, i fuochi e le esplosioni illuminano del loro colore il terreno, i muri e i personaggi vicini. Il gioco originale non ha questo effetto. Usa la scheda grafica.")
TX(T_AJ_REBOTE_OPCS, "No;Suave;Media;Fuerte", "No;Soft;Medium;Strong",
    "Non;Légère;Moyenne;Forte",
    "Nein;Leicht;Mittel;Stark",
    "No;Leggera;Media;Forte")
TX(T_AJ_REFLEJOS_NOMBRE, "Reflejos en el suelo", "Floor reflections",
    "Reflets au sol",
    "Bodenspiegelungen",
    "Riflessi sul pavimento")
TX(T_AJ_REFLEJOS_AYUDA, "Los suelos pulidos de las naves, los edificios y los palacios reflejan lo que tienen encima. En los niveles de tierra, hierba o arena no cambia nada. El juego original no lo tiene. Usa la tarjeta gráfica.",
                        "The polished floors of ships, buildings and palaces reflect what stands on them. Levels with earth, grass or sand do not change. The original game does not have it. Uses the graphics card.",
    "Les sols polis des vaisseaux, des bâtiments et des palais reflètent ce qui s’y trouve. Les niveaux de terre, d’herbe ou de sable ne changent pas. Cet effet n’existe pas dans le jeu d’origine. Il utilise la carte graphique.",
    "Die polierten Böden von Schiffen, Gebäuden und Palästen spiegeln, was auf ihnen steht. Level mit Erde, Gras oder Sand bleiben unverändert. Das Originalspiel hat diesen Effekt nicht. Er nutzt die Grafikkarte.",
    "I pavimenti lucidi delle navi, degli edifici e dei palazzi riflettono ciò che vi sta sopra. I livelli di terra, erba o sabbia non cambiano. Il gioco originale non ha questo effetto. Usa la scheda grafica.")
TX(T_AJ_REFLEJOS_OPCS, "No;Suaves;Medios;Fuertes", "No;Soft;Medium;Strong",
    "Non;Légers;Moyens;Forts",
    "Nein;Leicht;Mittel;Stark",
    "No;Leggeri;Medi;Forti")
TX(T_SEC_LUZ, "Iluminación nueva", "New lighting",
    "Nouvel éclairage",
    "Neue Beleuchtung",
    "Nuova illuminazione")
#endif
