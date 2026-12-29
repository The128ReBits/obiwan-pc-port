/* configurador_obiwan_ajustes_tr.h -- French, German and Italian texts of the
 * settings in tools/obiwan_ajustes.h (names, help and option lists). UTF-8.
 *
 * TR("English text exactly as in obiwan_ajustes.h", "français", "Deutsch", "italiano")
 * An option list keeps the same number of items, in the same order.
 * comprobar_textos.py fails if a setting has no row here (or in aj_tr of
 * configurador_obiwan.c), if a row is no longer used, or if the items differ. */

TR("Yes;No",
   "Oui;Non",
   "Ja;Nein",
   "Sì;No")
TR("No;Yes",
   "Non;Oui",
   "Nein;Ja",
   "No;Sì")
TR("Game folder",
   "Dossier du jeu",
   "Spielordner",
   "Cartella del gioco")
TR("Empty: private\\game\\<edition>. Change it only if the game files are somewhere else.",
   "Vide : private\\game\\<édition>. À modifier seulement si les fichiers du jeu sont ailleurs.",
   "Leer: private\\game\\<Edition>. Nur ändern, wenn die Spieldateien woanders liegen.",
   "Vuoto: private\\game\\<edizione>. Cambiala solo se i file del gioco sono in un altro posto.")
TR("Saves folder",
   "Dossier des sauvegardes",
   "Ordner für Spielstände",
   "Cartella dei salvataggi")
TR("Empty: %LOCALAPPDATA%\\ObiWanRecomp-dev\\saves\\jugar-codex-audio (USA), the usual one.",
   "Vide : %LOCALAPPDATA%\\ObiWanRecomp-dev\\saves\\jugar-codex-audio (USA), le dossier habituel.",
   "Leer: %LOCALAPPDATA%\\ObiWanRecomp-dev\\saves\\jugar-codex-audio (USA), der übliche Ordner.",
   "Vuoto: %LOCALAPPDATA%\\ObiWanRecomp-dev\\saves\\jugar-codex-audio (USA), quella di sempre.")
TR("Configurator language",
   "Langue du configurateur",
   "Sprache des Konfigurators",
   "Lingua del configuratore")
TR("Language of this window. The game's language depends on the edition.",
   "Langue de cette fenêtre. La langue du jeu dépend de l’édition.",
   "Sprache dieses Fensters. Die Sprache des Spiels hängt von der Edition ab.",
   "Lingua di questa finestra. La lingua del gioco dipende dall’edizione.")
TR("Español;English;Français;Deutsch;Italiano",
   "Español;English;Français;Deutsch;Italiano",
   "Español;English;Français;Deutsch;Italiano",
   "Español;English;Français;Deutsch;Italiano")
TR("Game edition",
   "Édition du jeu",
   "Spieledition",
   "Edizione del gioco")
TR("Spain, France, Germany and Italy use PAL voices and text with the USA executable. Import that edition and the USA one.",
   "L’Espagne, la France, l’Allemagne et l’Italie utilisent les voix et textes PAL avec l’exécutable américain. Importez cette édition et l’édition américaine.",
   "Spanien, Frankreich, Deutschland und Italien nutzen PAL-Stimmen und -Texte mit der US-Programmdatei. Importiere diese Edition und die US-Edition.",
   "Spagna, Francia, Germania e Italia usano voci e testi PAL con l’eseguibile USA. Importa quell’edizione e quella USA.")
TR("USA (English);Europe (English, PAL);Spain (Spanish, PAL);France (French, PAL);Germany (German, PAL);Italy (Italian, PAL)",
   "États-Unis (anglais);Europe (anglais, PAL);Espagne (espagnol, PAL);France (français, PAL);Allemagne (allemand, PAL);Italie (italien, PAL)",
   "USA (Englisch);Europa (Englisch, PAL);Spanien (Spanisch, PAL);Frankreich (Französisch, PAL);Deutschland (Deutsch, PAL);Italien (Italienisch, PAL)",
   "USA (inglese);Europa (inglese, PAL);Spagna (spagnolo, PAL);Francia (francese, PAL);Germania (tedesco, PAL);Italia (italiano, PAL)")
TR("Display mode",
   "Mode d’affichage",
   "Anzeigemodus",
   "Modalità schermo")
TR("Window or borderless fullscreen (covers the monitor). There is no exclusive fullscreen. F11 or Alt+Enter switch in game.",
   "Fenêtre ou plein écran sans bordure (couvre l’écran). Il n’y a pas de plein écran exclusif. F11 ou Alt+Entrée pour changer en jeu.",
   "Fenster oder randloses Vollbild (füllt den Monitor). Es gibt kein exklusives Vollbild. F11 oder Alt+Eingabe wechselt im Spiel.",
   "Finestra o schermo intero senza bordi (copre il monitor). Non esiste lo schermo intero esclusivo. F11 o Alt+Invio cambiano nel gioco.")
TR("Window;Borderless fullscreen",
   "Fenêtre;Plein écran sans bordure",
   "Fenster;Randloses Vollbild",
   "Finestra;Schermo intero senza bordi")
TR("Monitor",
   "Écran",
   "Monitor",
   "Monitor")
TR("0 = the main one. 1, 2... = monitor number N as Windows counts them. If missing, the main one.",
   "0 = l’écran principal. 1, 2... = l’écran numéro N selon Windows. S’il n’existe pas, l’écran principal.",
   "0 = der Hauptmonitor. 1, 2... = Monitor Nummer N laut Windows. Fehlt er, wird der Hauptmonitor verwendet.",
   "0 = il principale. 1, 2... = il monitor numero N secondo Windows. Se non esiste, il principale.")
TR("Window size",
   "Taille de la fenêtre",
   "Fenstergröße",
   "Dimensione della finestra")
TR("Times 640x480. 2 = 1280x960. If it does not fit, it shrinks to the desktop.",
   "Multiple de 640x480. 2 = 1280x960. Si elle ne tient pas, elle est réduite à la taille du bureau.",
   "Vielfaches von 640x480. 2 = 1280x960. Passt es nicht, wird es an den Desktop angepasst.",
   "Multiplo di 640x480. 2 = 1280x960. Se non ci sta, si adatta al desktop.")
TR("Picture shape",
   "Format de l’image",
   "Bildformat",
   "Formato dell’immagine")
TR("4:3 is the original aspect ratio. Widescreen is experimental and may show effects and interface glitches.",
   "4:3 est le format d’origine. Les formats larges sont expérimentaux et peuvent présenter des défauts dans les effets et l’interface.",
   "4:3 ist das Originalformat. Breitbild ist experimentell und kann Fehler bei Effekten und Anzeigen zeigen.",
   "4:3 è il formato originale. I formati panoramici sono sperimentali e possono mostrare difetti negli effetti e nell’interfaccia.")
TR("4:3 (original);16:10;16:9;21:9",
   "4:3 (d’origine);16:10;16:9;21:9",
   "4:3 (Original);16:10;16:9;21:9",
   "4:3 (originale);16:10;16:9;21:9")
TR("True widescreen camera",
   "Vraie caméra panoramique",
   "Echte Breitbildkamera",
   "Vera telecamera panoramica")
TR("Only matters in widescreen. Yes: the 3D camera sees more at the sides, undistorted. No: the usual 4:3 picture stretched wide.",
   "Ne compte qu’en format large. Oui : la caméra 3D voit davantage sur les côtés, sans déformation. Non : l’image 4:3 habituelle étirée en largeur.",
   "Nur im Breitbild wichtig. Ja: Die 3D-Kamera zeigt an den Seiten mehr, ohne Verzerrung. Nein: das übliche 4:3-Bild, in die Breite gezogen.",
   "Conta solo nei formati panoramici. Sì: la telecamera 3D vede di più ai lati, senza deformare. No: la solita immagine 4:3 allargata.")
TR("Field of view (FOV) %",
   "Champ de vision (FOV) %",
   "Sichtfeld (FOV) %",
   "Campo visivo (FOV) %")
TR("100 keeps the original camera for the chosen aspect ratio. Raise it to see more of each 3D scene.",
   "100 garde la caméra d’origine pour le format choisi. Augmentez la valeur pour voir une plus grande partie des scènes 3D.",
   "100 behält die Originalkamera für das gewählte Format bei. Höhere Werte zeigen mehr von jeder 3D-Szene.",
   "100 mantiene la telecamera originale per il formato scelto. Aumenta il valore per vedere di più nelle scene 3D.")
TR("Draw distance %",
   "Distance d’affichage %",
   "Sichtweite %",
   "Distanza visiva %")
TR("100 keeps each scene's original limit. Higher values can reveal more distant objects and lower frame rates.",
   "100 garde la limite d’origine de chaque scène. Une valeur plus élevée peut montrer plus d’objets lointains et réduire les FPS.",
   "100 behält die ursprüngliche Grenze jeder Szene bei. Höhere Werte können mehr entfernte Objekte zeigen und die FPS senken.",
   "100 mantiene il limite originale di ogni scena. Valori più alti possono mostrare più oggetti lontani e ridurre gli FPS.")
TR("Stretch the picture",
   "Étirer l’image",
   "Bild strecken",
   "Allarga l’immagine")
TR("Yes: fills the window even if distorted. No: keeps the shape with black bars.",
   "Oui : remplit la fenêtre, même si l’image est déformée. Non : garde les proportions avec des bandes noires.",
   "Ja: füllt das Fenster, auch wenn das Bild verzerrt wird. Nein: behält das Format mit schwarzen Balken bei.",
   "Sì: riempie la finestra anche se deforma. No: mantiene il formato con bande nere.")
TR("HUD in widescreen",
   "Interface (HUD) en format large",
   "HUD im Breitbild",
   "Interfaccia (HUD) in panoramico")
TR("Original preserves icon proportions. Stretched widens the interface with the picture.",
   "D’origine conserve les proportions des icônes. Étirée élargit l’interface avec l’image.",
   "Original behält die Proportionen der Symbole bei. Gestreckt verbreitert die Anzeigen mit dem Bild.",
   "Originali conserva le proporzioni delle icone. Allargata estende l’interfaccia insieme all’immagine.")
TR("Original proportions;Stretched",
   "Proportions d’origine;Étirée",
   "Originalproportionen;Gestreckt",
   "Proporzioni originali;Allargata")
TR("Widescreen cutscenes",
   "Cinématiques en format large",
   "Zwischensequenzen im Breitbild",
   "Filmati in panoramico")
TR("In widescreen, Fit preserves the entire video and its subtitles. Stretch fills the window by changing its proportions. Both remove the black bars in in-game cutscenes.",
   "En format large, Ajuster conserve toute la vidéo et ses sous-titres. Étirer remplit la fenêtre en changeant les proportions. Les deux retirent les bandes noires des scènes du jeu.",
   "Im Breitbild behält Anpassen das ganze Video samt Untertiteln bei. Strecken füllt das Fenster und ändert die Proportionen. Beide entfernen die schwarzen Balken in Szenen mit Spielgrafik.",
   "In panoramico, Adatta conserva tutto il video e i sottotitoli. Allarga riempie la finestra cambiando le proporzioni. Entrambi tolgono le bande nere dalle scene di gioco.")
TR("Original;Fit;Stretch",
   "D’origine;Ajuster;Étirer",
   "Original;Anpassen;Strecken",
   "Originale;Adatta;Allarga")
TR("Menus and introduction",
   "Menus et introduction",
   "Menüs und Einleitung",
   "Menu e introduzione")
TR("Adapted keeps the proportions of the original content and extends the background outwards. 4:3 keeps the bars. Stretch fits all artwork to the width.",
   "Adapté garde les proportions du contenu d’origine et prolonge le fond sur les côtés. 4:3 garde les bandes. Étirer ajuste tout le dessin à la largeur.",
   "Angepasst behält die Proportionen des Originalinhalts bei und erweitert den Hintergrund zu den Seiten. 4:3 behält die Balken bei. Strecken passt alles an die Breite an.",
   "Adattato mantiene le proporzioni del contenuto originale ed estende lo sfondo ai lati. 4:3 mantiene le bande. Allarga adatta tutto il disegno alla larghezza.")
TR("4:3 (original);Adapted;Stretch",
   "4:3 (d’origine);Adapté;Étirer",
   "4:3 (Original);Angepasst;Strecken",
   "4:3 (originale);Adattato;Allarga")
TR("Frame pacing",
   "Rythme des images",
   "Bildtakt",
   "Ritmo delle immagini")
TR("Free: as until now (the game sets its own pace). Xbox: waits for the emulated vblank like the console. Vsync: waits for the monitor.",
   "Libre : comme jusqu’ici (le jeu fixe son propre rythme). Xbox : attend le vblank émulé, comme la console. Vsync : attend l’écran.",
   "Frei: wie bisher (das Spiel gibt sein eigenes Tempo vor). Xbox: wartet wie die Konsole auf den emulierten VBlank. Vsync: wartet auf den Monitor.",
   "Libero: come finora (il gioco segue il proprio ritmo). Xbox: aspetta il vblank emulato come la console. Vsync: aspetta il monitor.")
TR("Free (as until now);Xbox pacing;Xbox pacing (edge);Vertical sync",
   "Libre (comme jusqu’ici);Rythme Xbox;Rythme Xbox (front);Synchronisation verticale",
   "Frei (wie bisher);Xbox-Takt;Xbox-Takt (Flanke);Vertikale Synchronisation",
   "Libero (come finora);Ritmo Xbox;Ritmo Xbox (fronte);Sincronia verticale")
TR("Presentation FPS cap",
   "Limite de FPS à l’écran",
   "FPS-Grenze der Anzeige",
   "Limite FPS dello schermo")
TR("0 disables this additional cap. You can set a ceiling, for example 144 or 480 FPS.",
   "0 désactive cette limite supplémentaire. Vous pouvez fixer un plafond, par exemple 144 ou 480 FPS.",
   "0 schaltet diese zusätzliche Grenze ab. Du kannst eine Obergrenze setzen, zum Beispiel 144 oder 480 FPS.",
   "0 disattiva questo limite aggiuntivo. Puoi impostare un tetto, per esempio 144 o 480 FPS.")
TR("Engine FPS cap",
   "Limite de FPS du moteur",
   "FPS-Grenze der Engine",
   "Limite FPS del motore")
TR("0 removes the engine cap. Select 120 to restore the original engine pacing.",
   "0 supprime la limite interne. Choisissez 120 pour retrouver le rythme d’origine du moteur.",
   "0 hebt die interne Grenze auf. Mit 120 läuft die Engine wieder im ursprünglichen Takt.",
   "0 toglie il limite interno. Scegli 120 per tornare al ritmo originale del motore.")
TR("Allow tearing without vsync",
   "Autoriser le tearing sans vsync",
   "Tearing ohne Vsync erlauben",
   "Consenti il tearing senza vsync")
TR("Yes: less lag, a tear line may show. No: no tearing, a bit more lag.",
   "Oui : moins de retard, une ligne de coupure peut apparaître. Non : pas de coupure, un peu plus de retard.",
   "Ja: weniger Verzögerung, eine Risslinie kann sichtbar sein. Nein: kein Tearing, etwas mehr Verzögerung.",
   "Sì: meno ritardo, può vedersi una linea di taglio. No: nessun taglio, un po’ più di ritardo.")
TR("Quick preset",
   "Profil rapide",
   "Schnellprofil",
   "Profilo rapido")
TR("Sets internal resolution, anti-aliasing and texture filtering. The 1440p, 4K, 5K, 8K and Ultimate presets also select 16:9. Ultimate also turns on the new lighting.",
   "Règle la résolution interne, l’anticrénelage et le filtrage des textures. Les profils 1440p, 4K, 5K, 8K et Ultimate choisissent aussi le 16:9. Ultimate active en plus le nouvel éclairage.",
   "Stellt interne Auflösung, Kantenglättung und Texturfilter ein. Die Profile 1440p, 4K, 5K, 8K und Ultimate wählen auch 16:9. Ultimate schaltet zusätzlich die neue Beleuchtung ein.",
   "Imposta risoluzione interna, antialiasing e filtro delle texture. I profili 1440p, 4K, 5K, 8K e Ultimate attivano anche il 16:9. Ultimate accende inoltre la nuova illuminazione.")
TR("Low;Medium;High;1440p widescreen;4K widescreen;Ultra 4K;5K;8K;Ultimate (4K + new lighting);Custom",
   "Bas;Moyen;Élevé;1440p large;4K large;Ultra 4K;5K;8K;Ultimate (4K + nouvel éclairage);Personnalisé",
   "Niedrig;Mittel;Hoch;1440p Breitbild;4K Breitbild;Ultra 4K;5K;8K;Ultimate (4K + neue Beleuchtung);Benutzerdefiniert",
   "Basso;Medio;Alto;1440p panoramico;4K panoramico;Ultra 4K;5K;8K;Ultimate (4K + nuova luce);Personalizzato")
TR("Internal resolution",
   "Résolution interne",
   "Interne Auflösung",
   "Risoluzione interna")
TR("Scale relative to 480 lines. At 16:9, 4.5× is 3840×2160 and 9× is 7680×4320. Higher scales need more VRAM.",
   "Échelle par rapport à 480 lignes. En 16:9, 4,5× donne 3840×2160 et 9× donne 7680×4320. Les grandes échelles demandent plus de VRAM.",
   "Skalierung bezogen auf 480 Zeilen. Bei 16:9 entspricht 4,5× 3840×2160 und 9× 7680×4320. Höhere Werte brauchen mehr VRAM.",
   "Scala rispetto a 480 linee. In 16:9, 4,5× è 3840×2160 e 9× è 7680×4320. Le scale alte richiedono più VRAM.")
TR("1x (original);1.5x;2x;3x (1440p);4x;4.5x (2160p);6x (2880p);9x (4320p)",
   "1x (d’origine);1,5x;2x;3x (1440p);4x;4,5x (2160p);6x (2880p);9x (4320p)",
   "1x (Original);1,5x;2x;3x (1440p);4x;4,5x (2160p);6x (2880p);9x (4320p)",
   "1x (originale);1,5x;2x;3x (1440p);4x;4,5x (2160p);6x (2880p);9x (4320p)")
TR("Anti-aliasing",
   "Anticrénelage",
   "Kantenglättung",
   "Antialiasing")
TR("Removes jagged edges. MSAA is more faithful; FXAA is cheaper and a bit blurry.",
   "Supprime l’effet d’escalier. Le MSAA est plus fidèle ; le FXAA coûte moins cher et rend l’image un peu floue.",
   "Entfernt Treppenkanten. MSAA ist originalgetreuer; FXAA braucht weniger Leistung und ist etwas unscharf.",
   "Toglie i bordi seghettati. MSAA è più fedele; FXAA è più leggero e un po’ sfocato.")
TR("Off;FXAA;MSAA 2x;MSAA 4x;MSAA 8x;MSAA 4x + FXAA;MSAA 8x + FXAA",
   "Non;FXAA;MSAA 2x;MSAA 4x;MSAA 8x;MSAA 4x + FXAA;MSAA 8x + FXAA",
   "Aus;FXAA;MSAA 2x;MSAA 4x;MSAA 8x;MSAA 4x + FXAA;MSAA 8x + FXAA",
   "No;FXAA;MSAA 2x;MSAA 4x;MSAA 8x;MSAA 4x + FXAA;MSAA 8x + FXAA")
TR("Anisotropic filtering",
   "Filtrage anisotrope",
   "Anisotrope Filterung",
   "Filtro anisotropico")
TR("Sharper far floors and walls. Cheap.",
   "Sols et murs lointains plus nets. Peu coûteux.",
   "Schärfere Böden und Wände in der Ferne. Kostet wenig Leistung.",
   "Pavimenti e pareti lontani più nitidi. Costa poco.")
TR("1x (original);2x;4x;8x;16x",
   "1x (d’origine);2x;4x;8x;16x",
   "1x (Original);2x;4x;8x;16x",
   "1x (originale);2x;4x;8x;16x")
TR("Mipmaps",
   "Mipmaps",
   "Mipmaps",
   "Mipmap")
TR("Yes: far textures do not shimmer. No: only for tests.",
   "Oui : les textures lointaines ne scintillent pas. Non : seulement pour des tests.",
   "Ja: Entfernte Texturen flimmern nicht. Nein: nur für Tests.",
   "Sì: le texture lontane non sfarfallano. No: solo per prove.")
TR("Brightness (gamma) %",
   "Luminosité (gamma) %",
   "Helligkeit (Gamma) %",
   "Luminosità (gamma) %")
TR("100 keeps the original brightness.",
   "100 garde la luminosité d’origine.",
   "100 behält die ursprüngliche Helligkeit bei.",
   "100 mantiene la luminosità originale.")
TR("Sharpening %",
   "Netteté %",
   "Schärfe %",
   "Nitidezza %")
TR("Sharpens detail after rendering. High values can emphasize edges and noise.",
   "Accentue les détails une fois l’image dessinée. Des valeurs élevées peuvent souligner les contours et le bruit.",
   "Schärft Details nach dem Zeichnen des Bildes. Hohe Werte können Kanten und Rauschen betonen.",
   "Accentua i dettagli dopo aver disegnato l’immagine. Valori alti possono evidenziare bordi e rumore.")
TR("Saturation %",
   "Saturation %",
   "Sättigung %",
   "Saturazione %")
TR("0 gives grayscale with the original color style. 100 keeps the original saturation.",
   "0 donne une image en niveaux de gris avec le style de couleur d’origine. 100 garde la saturation d’origine.",
   "0 ergibt mit dem originalen Farbstil ein Graustufenbild. 100 behält die ursprüngliche Sättigung bei.",
   "0 dà un’immagine in scala di grigi con lo stile di colore originale. 100 mantiene la saturazione originale.")
TR("Color style",
   "Style de couleur",
   "Farbstil",
   "Stile di colore")
TR("Changes the contrast and color palette of the final image.",
   "Change le contraste et la palette de couleurs de l’image finale.",
   "Ändert Kontrast und Farbpalette des fertigen Bildes.",
   "Cambia il contrasto e la gamma di colori dell’immagine finale.")
TR("Original;Cinematic;Vivid;Muted",
   "D’origine;Cinéma;Vif;Doux",
   "Original;Filmisch;Kräftig;Gedämpft",
   "Originale;Cinematografico;Vivace;Tenue")
TR("Color style strength %",
   "Intensité du style %",
   "Stärke des Farbstils %",
   "Intensità dello stile %")
TR("Controls how strongly the chosen color style is applied.",
   "Détermine l’intensité du style de couleur choisi.",
   "Legt fest, wie stark der gewählte Farbstil angewendet wird.",
   "Regola quanto viene applicato lo stile di colore scelto.")
TR("Distant texture detail",
   "Détail des textures lointaines",
   "Details entfernter Texturen",
   "Dettaglio delle texture lontane")
TR("0 uses the original texture levels. Negative values sharpen detail and positive values reduce shimmering.",
   "0 utilise les niveaux de texture d’origine. Les valeurs négatives donnent plus de détail, les positives réduisent le scintillement.",
   "0 nutzt die ursprünglichen Texturstufen. Negative Werte zeigen mehr Details, positive verringern das Flimmern.",
   "0 usa i livelli di texture originali. I valori negativi danno più dettaglio e quelli positivi riducono lo sfarfallio.")
TR("HDR output",
   "Sortie HDR",
   "HDR-Ausgabe",
   "Uscita HDR")
TR("Uses HDR when the monitor and Windows have it enabled. The game's lighting stays original.",
   "Utilise le HDR s’il est activé sur l’écran et dans Windows. L’éclairage du jeu reste celui d’origine.",
   "Nutzt HDR, wenn es am Monitor und in Windows eingeschaltet ist. Die Beleuchtung des Spiels bleibt original.",
   "Usa l’HDR se è attivo sul monitor e in Windows. L’illuminazione del gioco resta quella originale.")
TR("HDR paper white (nits)",
   "Blanc de référence HDR (nits)",
   "HDR-Referenzweiß (Nits)",
   "Bianco di riferimento HDR (nit)")
TR("Controls white brightness while HDR output is active.",
   "Règle la luminosité du blanc quand la sortie HDR est active.",
   "Regelt die Helligkeit von Weiß bei aktiver HDR-Ausgabe.",
   "Regola la luminosità del bianco quando l’uscita HDR è attiva.")
TR("Shadow filtering",
   "Filtrage des ombres",
   "Schattenfilter",
   "Filtro delle ombre")
TR("Both options apply the same soft filter. Fast combines four grouped reads and Reference uses nine.",
   "Les deux options appliquent le même adoucissement. Rapide combine quatre lectures groupées et Référence en utilise neuf.",
   "Beide Optionen glätten gleich. Schnell fasst vier gebündelte Abfragen zusammen, Referenz verwendet neun.",
   "Le due opzioni applicano la stessa sfumatura. Rapido combina quattro letture raggruppate e Riferimento ne usa nove.")
TR("Fast;Reference",
   "Rapide;Référence",
   "Schnell;Referenz",
   "Rapido;Riferimento")
TR("Soft shadows",
   "Ombres douces",
   "Weiche Schatten",
   "Ombre morbide")
TR("Yes: blurred shadow edge (3×3). No: the exact original Xbox edge (2×2), harder.",
   "Oui : bord d’ombre adouci (3×3). Non : le bord exact de la Xbox d’origine (2×2), plus dur.",
   "Ja: weichgezeichneter Schattenrand (3×3). Nein: der exakte Rand der originalen Xbox (2×2), härter.",
   "Sì: bordo dell’ombra sfumato (3×3). No: il bordo esatto della Xbox originale (2×2), più netto.")
TR("Renderer",
   "Moteur de rendu",
   "Renderer",
   "Motore grafico")
TR("Direct3D 11 is the normal one. Software (v0.16) is slow and only for comparing. Vulkan only if there is a dxvk folder next to the game.",
   "Direct3D 11 est le choix normal. Logiciel (v0.16) est lent et sert seulement à comparer. Vulkan seulement s’il y a un dossier dxvk à côté du jeu.",
   "Direct3D 11 ist der Normalfall. Software (v0.16) ist langsam und nur zum Vergleichen da. Vulkan nur, wenn neben dem Spiel ein Ordner dxvk liegt.",
   "Direct3D 11 è quello normale. Software (v0.16) è lento e serve solo per confrontare. Vulkan solo se c’è una cartella dxvk accanto al gioco.")
TR("Direct3D 11;Software (v0.16);Vulkan (DXVK)",
   "Direct3D 11;Logiciel (v0.16);Vulkan (DXVK)",
   "Direct3D 11;Software (v0.16);Vulkan (DXVK)",
   "Direct3D 11;Software (v0.16);Vulkan (DXVK)")
TR("Shader cache",
   "Cache des shaders",
   "Shader-Cache",
   "Cache degli shader")
TR("Yes: the second start is smoother (shadercache folder next to the game).",
   "Oui : le deuxième démarrage est plus fluide (dossier shadercache à côté du jeu).",
   "Ja: Der zweite Start läuft flüssiger (Ordner shadercache neben dem Spiel).",
   "Sì: il secondo avvio è più fluido (cartella shadercache accanto al gioco).")
TR("Audio format",
   "Format audio",
   "Audioformat",
   "Formato audio")
TR("Auto follows the speaker setup in Windows. Stereo centers cutscene voices.",
   "Auto suit la configuration des haut-parleurs de Windows. Stéréo place au centre les voix des cinématiques.",
   "Automatisch folgt der Lautsprechereinstellung in Windows. Stereo legt die Stimmen der Zwischensequenzen in die Mitte.",
   "Automatico segue gli altoparlanti configurati in Windows. Stereo porta al centro le voci dei filmati.")
TR("Auto;Stereo;5.1",
   "Auto;Stéréo;5.1",
   "Automatisch;Stereo;5.1",
   "Automatico;Stereo;5.1")
TR("Master volume",
   "Volume général",
   "Gesamtlautstärke",
   "Volume generale")
TR("All game sound. Separate music, voice and effects is not possible: the game mixes them before they reach the PC.",
   "Tout le son du jeu. Régler séparément musique, voix et effets est impossible : le jeu les mélange avant qu’ils n’arrivent au PC.",
   "Der gesamte Ton. Musik, Stimmen und Effekte lassen sich nicht getrennt regeln: Das Spiel mischt sie, bevor sie den PC erreichen.",
   "Tutto il suono del gioco. Musica, voci ed effetti separati non sono possibili: il gioco li mescola prima che arrivino al PC.")
TR("Sound effects (reverb)",
   "Effets sonores (réverbération)",
   "Klangeffekte (Hall)",
   "Effetti sonori (riverbero)")
TR("Yes: the Xbox sound chip is emulated in full and the game adds its reverb and effects. Uses more CPU; if the PC can't keep up, the game drops them by itself. No: the sound without effects, as in 0.5.2.",
   "Oui : la puce sonore de la Xbox est entièrement émulée et le jeu ajoute sa réverbération et ses effets. Utilise plus de CPU ; si le PC ne suit pas, le jeu les retire de lui-même. Non : le son sans effets, comme dans la 0.5.2.",
   "Ja: Der Soundchip der Xbox wird vollständig emuliert und das Spiel fügt Hall und Effekte hinzu. Braucht mehr CPU; kommt der PC nicht nach, lässt das Spiel sie selbst weg. Nein: Ton ohne Effekte wie in 0.5.2.",
   "Sì: il chip sonoro della Xbox viene emulato per intero e il gioco aggiunge riverbero ed effetti. Usa più CPU; se il PC non ce la fa, il gioco li toglie da solo. No: il suono senza effetti della 0.5.2.")
TR("Sound output",
   "Sortie audio",
   "Tonausgabe",
   "Uscita audio")
TR("Empty: the Windows default output. If the chosen one is missing, the default.",
   "Vide : la sortie par défaut de Windows. Si celle choisie n’existe pas, la sortie par défaut.",
   "Leer: die Standardausgabe von Windows. Fehlt die gewählte, wird die Standardausgabe verwendet.",
   "Vuoto: l’uscita predefinita di Windows. Se quella scelta non esiste, usa la predefinita.")
TR("Sound buffers",
   "Tampons audio",
   "Audiopuffer",
   "Buffer audio")
TR("More buffers: fewer dropouts and a bit more lag. Fewer: the opposite.",
   "Plus de tampons : moins de coupures et un peu plus de retard. Moins : l’inverse.",
   "Mehr Puffer: weniger Aussetzer und etwas mehr Verzögerung. Weniger: umgekehrt.",
   "Più buffer: meno interruzioni e un po’ più di ritardo. Meno: il contrario.")
TR("Buffer size",
   "Taille de chaque tampon",
   "Puffergröße",
   "Dimensione di ogni buffer")
TR("Samples per buffer (512 = 10.7 ms). Raise it if you hear crackles.",
   "Échantillons par tampon (512 = 10,7 ms). Augmentez si vous entendez des craquements.",
   "Samples pro Puffer (512 = 10,7 ms). Erhöhen, wenn du ein Knistern hörst.",
   "Campioni per buffer (512 = 10,7 ms). Aumentalo se senti dei crepitii.")
TR("512;128;256;1024;2048;4096",
   "512;128;256;1024;2048;4096",
   "512;128;256;1024;2048;4096",
   "512;128;256;1024;2048;4096")
TR("Controller rumble",
   "Vibration de la manette",
   "Controller-Vibration",
   "Vibrazione del controller")
TR("Yes: the controller rumbles when the game asks.",
   "Oui : la manette vibre quand le jeu le demande.",
   "Ja: Der Controller vibriert, wenn das Spiel es verlangt.",
   "Sì: il controller vibra quando il gioco lo richiede.")
TR("Stick dead zone (%)",
   "Zone morte des sticks (%)",
   "Totzone der Sticks (%)",
   "Zona morta degli stick (%)")
TR("0 = unchanged. Raise it if the character moves with the stick released.",
   "0 = inchangé. Augmentez si le personnage bouge alors que le stick est relâché.",
   "0 = unverändert. Erhöhen, wenn sich die Figur bei losgelassenem Stick bewegt.",
   "0 = invariata. Aumentala se il personaggio si muove con lo stick rilasciato.")
TR("Invert controller axes",
   "Inverser les axes de la manette",
   "Controller-Achsen umkehren",
   "Inverti gli assi del controller")
TR("lx/ly = left stick horizontal/vertical; rx/ry = right stick.",
   "lx/ly = stick gauche horizontal/vertical ; rx/ry = stick droit.",
   "lx/ly = linker Stick horizontal/vertikal; rx/ry = rechter Stick.",
   "lx/ly = stick sinistro orizzontale/verticale; rx/ry = stick destro.")
TR("Swap controller sticks",
   "Échanger les sticks de la manette",
   "Controller-Sticks tauschen",
   "Scambia gli stick del controller")
TR("Yes: the right stick moves and the left one aims the saber.",
   "Oui : le stick droit déplace et le gauche manie le sabre.",
   "Ja: Der rechte Stick bewegt die Figur, der linke führt das Lichtschwert.",
   "Sì: lo stick destro muove e il sinistro controlla la spada.")
TR("Mouse sensitivity",
   "Sensibilité de la souris",
   "Mausempfindlichkeit",
   "Sensibilità del mouse")
TR("The mouse acts as the right stick (the saber). 1 = the usual.",
   "La souris remplace le stick droit (le sabre). 1 = valeur habituelle.",
   "Die Maus dient als rechter Stick (das Lichtschwert). 1 = wie gewohnt.",
   "Il mouse fa da stick destro (la spada). 1 = come sempre.")
TR("Mouse acceleration",
   "Accélération de la souris",
   "Mausbeschleunigung",
   "Accelerazione del mouse")
TR("1 = no acceleration. Higher: fast moves go further.",
   "1 = sans accélération. Plus : les mouvements rapides vont plus loin.",
   "1 = keine Beschleunigung. Höher: Schnelle Bewegungen reichen weiter.",
   "1 = nessuna accelerazione. Di più: i movimenti rapidi arrivano più lontano.")
TR("Mouse minimum push",
   "Poussée minimale de la souris",
   "Mindestausschlag der Maus",
   "Spinta minima del mouse")
TR("Share of the stick throw a small mouse move gives (so the game notices it).",
   "Part de la course du stick que donne un petit mouvement de souris (pour que le jeu le remarque).",
   "Anteil des Stickwegs, den eine kleine Mausbewegung auslöst (damit das Spiel sie bemerkt).",
   "Parte della corsa dello stick data da un piccolo movimento del mouse (perché il gioco lo noti).")
TR("Mouse throw",
   "Course de la souris",
   "Mausweg",
   "Corsa del mouse")
TR("Mouse pixels per poll that push the stick fully. Lower = more sensitive.",
   "Pixels de souris par lecture qui poussent le stick à fond. Moins = plus sensible.",
   "Mauspixel pro Abfrage, die den Stick voll ausschlagen lassen. Weniger = empfindlicher.",
   "Pixel del mouse per lettura che portano lo stick al massimo. Meno = più sensibile.")
TR("Invert mouse Y",
   "Inverser l’axe vertical de la souris",
   "Vertikale Mausachse umkehren",
   "Inverti l’asse verticale del mouse")
TR("Yes: moving the mouse up moves the saber down.",
   "Oui : monter la souris fait descendre le sabre.",
   "Ja: Maus nach oben bewegt das Lichtschwert nach unten.",
   "Sì: muovere il mouse in su abbassa la spada.")
TR("Mouse as left stick",
   "Souris comme stick gauche",
   "Maus als linker Stick",
   "Mouse come stick sinistro")
TR("Yes: the mouse moves the character and WASD the saber.",
   "Oui : la souris déplace le personnage et WASD manie le sabre.",
   "Ja: Die Maus bewegt die Figur und WASD das Lichtschwert.",
   "Sì: il mouse muove il personaggio e WASD la spada.")
TR("Saber hold (ms)",
   "Maintien du sabre (ms)",
   "Haltezeit des Lichtschwerts (ms)",
   "Mantenimento della spada (ms)")
TR("How long the last mouse movement is kept between two reads. Stops the saber snapping back to the centre with 125 Hz mice. 0 = as before.",
   "Durée pendant laquelle le dernier mouvement de souris est gardé entre deux lectures. Évite que le sabre revienne au centre par à-coups avec les souris 125 Hz. 0 = comme avant.",
   "Wie lange die letzte Mausbewegung zwischen zwei Abfragen gehalten wird. Verhindert, dass das Lichtschwert bei 125-Hz-Mäusen ruckartig zur Mitte zurückspringt. 0 = wie früher.",
   "Per quanto si mantiene l’ultimo movimento del mouse tra due letture. Evita che la spada torni al centro a scatti con mouse da 125 Hz. 0 = come prima.")
TR("Key or mouse button for this action. F7, F9, F11 and F12 are reserved.",
   "Touche ou bouton de souris pour cette action. F7, F9, F11 et F12 sont réservées.",
   "Taste oder Maustaste für diese Aktion. F7, F9, F11 und F12 sind reserviert.",
   "Tasto o pulsante del mouse per questa azione. F7, F9, F11 e F12 sono riservati.")
TR("Move up (left stick)",
   "Aller vers le haut (stick gauche)",
   "Nach oben (linker Stick)",
   "Muovi in alto (stick sin.)")
TR("Move down",
   "Aller vers le bas",
   "Nach unten",
   "Muovi in basso")
TR("Move left",
   "Aller à gauche",
   "Nach links",
   "Muovi a sinistra")
TR("Move right",
   "Aller à droite",
   "Nach rechts",
   "Muovi a destra")
TR("A button",
   "Bouton A",
   "A-Taste",
   "Pulsante A")
TR("B button",
   "Bouton B",
   "B-Taste",
   "Pulsante B")
TR("X button",
   "Bouton X",
   "X-Taste",
   "Pulsante X")
TR("Y button (no key)",
   "Bouton Y (sans touche)",
   "Y-Taste (keine Taste)",
   "Pulsante Y (nessun tasto)")
TR("White button",
   "Bouton blanc",
   "Weiße Taste",
   "Pulsante bianco")
TR("Black button",
   "Bouton noir",
   "Schwarze Taste",
   "Pulsante nero")
TR("Start",
   "Start",
   "Start",
   "Start")
TR("Start (second key)",
   "Start (deuxième touche)",
   "Start (zweite Taste)",
   "Start (secondo tasto)")
TR("Back",
   "Back",
   "Back",
   "Back")
TR("Left stick click",
   "Clic du stick gauche",
   "Linken Stick drücken",
   "Premi lo stick sinistro")
TR("Right stick click",
   "Clic du stick droit",
   "Rechten Stick drücken",
   "Premi lo stick destro")
TR("D-pad up",
   "Croix haut",
   "Steuerkreuz oben",
   "Croce direzionale su")
TR("D-pad down",
   "Croix bas",
   "Steuerkreuz unten",
   "Croce direzionale giù")
TR("D-pad left",
   "Croix gauche",
   "Steuerkreuz links",
   "Croce direzionale sinistra")
TR("D-pad right",
   "Croix droite",
   "Steuerkreuz rechts",
   "Croce direzionale destra")
TR("Left trigger",
   "Gâchette gauche",
   "Linker Trigger",
   "Grilletto sinistro")
TR("Right trigger",
   "Gâchette droite",
   "Rechter Trigger",
   "Grilletto destro")
TR("Unlock all levels",
   "Débloquer tous les niveaux",
   "Alle Level freischalten",
   "Sblocca tutti i livelli")
TR("Yes: the profile you load gets every level unlocked. The game writes it into the save the next time it saves and it cannot be undone: use a new profile if you want to keep yours.",
   "Oui : le profil que vous chargez aura tous les niveaux ouverts. Le jeu l’inscrit dans la partie à la prochaine sauvegarde et c’est irréversible : utilisez un nouveau profil pour garder le vôtre.",
   "Ja: Im geladenen Profil sind alle Level offen. Das Spiel schreibt das beim nächsten Speichern in den Spielstand und es lässt sich nicht rückgängig machen: Nimm ein neues Profil, wenn du deins behalten willst.",
   "Sì: il profilo che carichi avrà tutti i livelli aperti. Il gioco lo scrive nella partita al prossimo salvataggio e non si può annullare: usa un profilo nuovo se vuoi conservare il tuo.")
TR("Developer mode",
   "Mode développeur",
   "Entwicklermodus",
   "Modalità sviluppatore")
TR("Shows test switches. They can break the game: use them only to measure or compare.",
   "Affiche des réglages de test. Ils peuvent casser le jeu : à utiliser seulement pour mesurer ou comparer.",
   "Zeigt Testschalter. Sie können das Spiel kaputt machen: nur zum Messen oder Vergleichen verwenden.",
   "Mostra interruttori di prova. Possono rompere il gioco: usali solo per misurare o confrontare.")
TR("Yes = fix on (default). No = previous behaviour, to compare.",
   "Oui = correction active (par défaut). Non = comportement précédent, pour comparer.",
   "Ja = Korrektur an (Standard). Nein = früheres Verhalten, zum Vergleichen.",
   "Sì = correzione attiva (predefinito). No = comportamento precedente, per confrontare.")
TR("Off by default. Writes more to the log; does not change the game.",
   "Désactivée par défaut. Écrit davantage dans le journal ; ne change pas le jeu.",
   "Standardmäßig aus. Schreibt mehr ins Protokoll; ändert das Spiel nicht.",
   "Disattivata di norma. Scrive di più nel log; non cambia il gioco.")
TR("Fix TEX_LOD (mip level)",
   "Correction TEX_LOD (niveau de mipmap)",
   "Korrektur TEX_LOD (Mipmap-Stufe)",
   "Correzione TEX_LOD (livello mipmap)")
TR("Fix SHADOW_PCF (shadows)",
   "Correction SHADOW_PCF (ombres)",
   "Korrektur SHADOW_PCF (Schatten)",
   "Correzione SHADOW_PCF (ombre)")
TR("Fix APU_PANIC (audio)",
   "Correction APU_PANIC (audio)",
   "Korrektur APU_PANIC (Audio)",
   "Correzione APU_PANIC (audio)")
TR("Fix STREAM_STALE (voices)",
   "Correction STREAM_STALE (voix)",
   "Korrektur STREAM_STALE (Stimmen)",
   "Correzione STREAM_STALE (voci)")
TR("Fix LAST_SAMPLE (voices)",
   "Correction LAST_SAMPLE (voix)",
   "Korrektur LAST_SAMPLE (Stimmen)",
   "Correzione LAST_SAMPLE (voci)")
TR("Fix READ_BOUNCE (reads)",
   "Correction READ_BOUNCE (lectures)",
   "Korrektur READ_BOUNCE (Lesezugriffe)",
   "Correzione READ_BOUNCE (letture)")
TR("Fix GPU_WAIT (GPU wait)",
   "Correction GPU_WAIT (attente GPU)",
   "Korrektur GPU_WAIT (Warten auf GPU)",
   "Correzione GPU_WAIT (attesa GPU)")
TR("Fix SW_METHODS (NV2A methods)",
   "Correction SW_METHODS (méthodes NV2A)",
   "Korrektur SW_METHODS (NV2A-Methoden)",
   "Correzione SW_METHODS (metodi NV2A)")
TR("Fix MKB_LR (left Shift/Ctrl)",
   "Correction MKB_LR (Maj/Ctrl gauches)",
   "Korrektur MKB_LR (linke Umschalt-/Strg-Taste)",
   "Correzione MKB_LR (Maiusc/Ctrl sinistri)")
TR("Measure: all Measure ones (FPS, GPU, audio)",
   "Mesure : toutes celles de Mesurer (FPS, GPU, audio)",
   "Messung: alle von Messen (FPS, GPU, Audio)",
   "Misura: tutte quelle di Misura (FPS, GPU, audio)")
TR("Measure: time of every frame (CSV)",
   "Mesure : durée de chaque image (CSV)",
   "Messung: Dauer jedes Bildes (CSV)",
   "Misura: tempo di ogni immagine (CSV)")
TR("Measure: frame capture on F12",
   "Mesure : capture d’image avec F12",
   "Messung: Bildaufnahme mit F12",
   "Misura: cattura dell’immagine con F12")
TR("Measure: streamed voices (saves the audio)",
   "Mesure : voix en streaming (enregistre l’audio)",
   "Messung: gestreamte Stimmen (speichert den Ton)",
   "Misura: voci in streaming (salva l’audio)")
TR("Measure: file reads",
   "Mesure : lectures de fichiers",
   "Messung: Dateizugriffe",
   "Misura: letture di file")
TR("Measure: every unhandled NV2A method",
   "Mesure : toutes les méthodes NV2A non gérées",
   "Messung: alle nicht behandelten NV2A-Methoden",
   "Misura: tutti i metodi NV2A non gestiti")
TR("Game build",
   "Variante du jeu",
   "Spielvariante",
   "Variante del gioco")
TR("Folder inside build\\ with obiwan_recomp.exe. Useful to compare with earlier builds.",
   "Dossier dans build\\ contenant obiwan_recomp.exe. Sert à comparer avec des versions précédentes.",
   "Ordner in build\\ mit obiwan_recomp.exe. Nützlich zum Vergleich mit früheren Versionen.",
   "Cartella dentro build\\ con obiwan_recomp.exe. Serve per confrontare con versioni precedenti.")
TR("Extra variables",
   "Variables supplémentaires",
   "Zusätzliche Variablen",
   "Variabili aggiuntive")
TR("VAR=VALUE separated by ';' (only RECOMP_, OBIWAN_ or DXVK_). They can change the launcher's fixed variables: the game may not start.",
   "VAR=VALEUR séparées par « ; » (seulement RECOMP_, OBIWAN_ ou DXVK_). Elles peuvent changer les variables fixes du lanceur : le jeu peut ne pas démarrer.",
   "VAR=WERT, getrennt durch ';' (nur RECOMP_, OBIWAN_ oder DXVK_). Sie können die festen Variablen des Starters ändern: Das Spiel startet dann vielleicht nicht.",
   "VAR=VALORE separate da ';' (solo RECOMP_, OBIWAN_ o DXVK_). Possono cambiare le variabili fisse del launcher: il gioco potrebbe non avviarsi.")
