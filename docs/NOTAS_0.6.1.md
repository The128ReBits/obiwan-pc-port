# Star Wars: Obi-Wan for Windows · 0.6.1 (pre-alpha)

[English](#english) · [Español](#español)

Native PC port of the Xbox game made by **The128ReBits**, built on [obiwan-recomp](https://github.com/soltros/obiwan-recomp) by soltros and
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz. You need your own **USA** Xbox ISO; for Spanish,
French, German or Italian you also need that country's PAL ISO.

## English

A smaller update: the bugs from #25, and the things LucasArts left on the disc switched off. **This page contains spoilers.**

### 1. Fixes

Thank you to **leonkyo2-png** for the report in [#25](https://github.com/The128ReBits/obiwan-pc-port/issues/25).

| Report (#25) | What 0.6.1 does | Status |
|---|---|---|
| Buzzing in the Plo Koon arena, blue squares in the pause menu | The game's memory could be placed where the sound and graphics chips cannot reach it. It no longer is | Reproduced and fixed here; **please confirm** |
| Ship sound cut short | Streamed sounds were cut when the game's cached copy was incomplete. The copy is now checked | Reproduced here, but the cause on Leo's PC is deduced; **please confirm** |
| Mace Windu standing up in the council | The pose is now kept after putting the lightsaber away | Same as above; **please confirm** |

- **Three alarm lines that never played** in CAPTIVES OF THE FEDERATION are heard again. The script asked for recordings that do not exist, or had the line switched off.
- To compare, each fix can be turned off: `RECOMP_FIX_HEAP_ABOVE_WINDOW=0`, `RECOMP_FIX_CACHE_COPY_CHECK=0`, `RECOMP_FIX_POSE_AFTER_HOLSTER=0` and `RECOMP_FIX_MUTE_LINES=0`.

### 2. How to see the hidden content

Open `Configurar Obi-Wan.exe` and go to the new **Secrets** page. The three settings are there (also under Play) and all are **off by default**. Change what you want, press Save and start the mission.

| Setting | What it does |
|---|---|
| **Content LucasArts switched off** | Brings back everything in section 3. Some missions get harder. The game files are not changed |
| **Secret test menu** | Lets you open the menu in section 4 |
| **Unlock all levels** | Useful to go straight to a mission. It is written to the save and **cannot be undone**: use a new player profile |

### 3. What comes back, mission by mission

| Mission | What comes back |
|---|---|
| SABER ARENA | When you win the first arena, the training robot announces your victory. In Depa Billaba's, Qui-Gon speaks if you lose |
| THE INFORMANT | Two pairs of explosive barrels. If you get close, the thug next to them shoots them |
| SECRET OF THE BLACK HETH | Three more thugs, riding in the vehicles |
| IN THE JIN'HA SWAMP | Qui-Gon warns you about more Jin'ha |
| ESCAPE! | In the elevator hall, five more Jin'ha wake up and attack, and four mine lifts start moving |
| BETRAYAL | A bigger explosion, two more droids in each wave on the bridge and three more voices |
| STOWAWAY | Three hidden rewards in one place: full health, unlimited Force and invincibility |
| WITHIN THE PALACE | Obi-Wan has a line if the guide dies, and another if the wounded soldier dies |
| A QUEEN IN PERIL | The civilian who gives you grenades speaks (USA disc only) |
| THE TUSKEN CHIEF | The Tusken crowd can be heard |
| CAPTIVES OF THE FEDERATION | Three radio messages from Asha, a line from the squad leader, and six pilots who run for the exit and celebrate |
| GROUNDED! | Part 1: Asha explains why the radar dishes must be destroyed, one more Naboo soldier joins the courtyard attack, four hostages thank you and a droid orders the prisoners shot. Part 2: a cannon on the terrace fires at you |
| VALUABLE ASSISTANCE | The squad leader asks you by radio to protect his men |

The restored voices have no subtitles. With a dubbed disc they are dubbed, except the droid's, which is in English on every disc. With the Spanish, French, German and Italian discs, three small touches in one mission are missing.

### 4. The secret test menu

LucasArts used it to test the game. During a mission, press **both sticks together for half a second** (keyboard: left Shift + left Ctrl); the same closes it. Move with the D-pad or the left stick; **A** selects and **B** goes back. The game almost stops while it is open.

- **DEBUG:** `d_nodamage` makes you invincible; `timescale` changes the game speed.
- **SCRIPT COMMANDS:** kill or resurrect Obi-Wan, or fail the mission.
- **TEST OBJECTS:** places characters and objects in front of you.
- **TEST LEVELS:** `demo1` is against Mace Windu, `demo2` against the Tusken chief and `demo3` against Darth Maul, with their own lines. Others, such as `zoo` or `funhouse`, are not on the disc and do not load.
- One section is really called **"NO ONE USES THIS MENU"**.

It is an internal tool: not every entry has been tried, and some can close or break the current game. Use a separate player profile.

### 5. A secret in the normal game

In STOWAWAY, the control room has a holographic globe of Naboo. Press the four small buttons on the screens and it switches off. Nothing needs to be turned on.

### 6. Notes left by the programmers

They are inside the mission files and cannot be seen while playing:

- *"Crouching sniper (hidden dragon)"*: a sniper in THE INFORMANT, after the film.
- *"Added by Chris because Xiang forgot"*: in two missions.
- *"hey Darren and Brendan. Thanks for the work on the script."*: it goes on to ask them to end comments with slashes, for the colours in the writer's editor.
- *"This probably shouldn't loop, but it's so much fun!"*: rocks that keep falling in a test level.
- An enemy was left out *"because Jar Jar's DSC is gone"*: it relied on a file that no longer existed.
- `TheVoiceOfGod` is Asha on the radio, and `TerminateGod` silences her if Obi-Wan dies.
- `WaxOnWaxOff` switches the waterfalls on and off; `ObiMoonWalk` walks Obi-Wan to his starting point.
- `Tea Party`: two battle droids chatting, from an old version.

### 7. What cannot be restored

A whole mission, *The Gauntlet*, and a scene at the Sacred Place: their instructions remain, but the scenery is not on the disc. There are also 484 recorded voices the game does not use. Twelve are back, because the files show when they were meant to play.

### 8. Configurator

- New **Secrets** page with all of the above, in the five languages.
- Links to ModDB, YouTube, Instagram, Ko-fi, Patreon and GitHub under the menu, and the version number at the top.
- Texts that were still in English or Spanish are now translated into French, German and Italian.

### 9. Not tested yet

- The restored parts and voices were checked one by one, not by playing the whole game with them on.
- The twelve voices were heard only with the USA disc. The French, German and Italian versions have not been played through.
- Drops can still happen in GROUNDED!, A QUEEN IN PERIL, DARTH MAUL and RESCUE ON TATOOINE.

### Support and links

Everything is free. Supporting is voluntary: [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)

[YouTube](https://www.youtube.com/@The128ReBits) · [Instagram](https://www.instagram.com/the128rebits) · [ModDB](https://www.moddb.com/mods/star-wars-obi-wan-native-pc-port)

Built on the work of soltros, sp00nz, the xemu project and the TooTawersRecomp renderer.

## Español

Una actualización más pequeña: los fallos del #25 y lo que LucasArts dejó apagado en el disco. **Esta página cuenta detalles de las misiones.**

### 1. Arreglos

Gracias a **leonkyo2-png** por el aviso en [#25](https://github.com/The128ReBits/obiwan-pc-port/issues/25).

| Aviso (#25) | Qué hace la 0.6.1 | Estado |
|---|---|---|
| Zumbido en la arena de Plo Koon y cuadros azules en el menú de pausa | La memoria del juego podía quedar donde los chips de sonido y gráficos no llegan. Ya no pasa | Reproducido y arreglado aquí; **falta confirmarlo** |
| Sonido de la nave cortado | Algunos sonidos se cortaban si la copia en caché del juego estaba incompleta. Ahora se comprueba | Reproducido aquí, pero la causa en el PC de Leo es una deducción; **falta confirmarlo** |
| Mace Windu de pie en el consejo | Ahora conserva la postura después de guardar el sable | Igual que el anterior; **falta confirmarlo** |

- **Tres frases de alarma que nunca sonaban** en CAUTIVOS DE LA FEDERACIÓN vuelven a oírse. El guion pedía grabaciones que no existen, o tenía la frase apagada.
- Para comparar, cada arreglo se puede apagar: `RECOMP_FIX_HEAP_ABOVE_WINDOW=0`, `RECOMP_FIX_CACHE_COPY_CHECK=0`, `RECOMP_FIX_POSE_AFTER_HOLSTER=0` y `RECOMP_FIX_MUTE_LINES=0`.

### 2. Cómo ver lo oculto

Abre `Configurar Obi-Wan.exe` y entra en la página nueva **Secretos**. Ahí están los tres ajustes (también en Jugar), todos **apagados por defecto**. Cambia lo que quieras, pulsa Guardar y empieza la misión.

| Ajuste | Qué hace |
|---|---|
| **Lo que LucasArts dejó apagado** | Devuelve todo lo del apartado 3. Algunas misiones son más difíciles. No cambia los archivos del juego |
| **Menú secreto de pruebas** | Permite abrir el menú del apartado 4 |
| **Desbloquear todos los niveles** | Sirve para ir directo a una misión. Queda escrito en la partida y **no se puede deshacer**: usa un perfil de jugador nuevo |

### 3. Lo que vuelve en cada misión

| Misión | Qué vuelve |
|---|---|
| ARENA DE BATALLA | Al ganar la primera arena, el robot de entrenamiento anuncia tu victoria. En la de Depa Billaba, Qui-Gon te habla si pierdes |
| EL INFORMADOR | Dos parejas de barriles explosivos. Si te acercas, el matón de al lado les dispara |
| EL SECRETO DE BLACK HETH | Tres matones más, montados en los vehículos |
| EN LA CIÉNAGA JIN'HA | Qui-Gon avisa de que puede haber más Jin'ha |
| ¡FUGA! | En la sala de los ascensores despiertan y atacan cinco Jin'ha más, y cuatro elevadores de la mina se ponen en marcha |
| TRAICIÓN | Una explosión más grande, dos droides más en cada oleada del puente y tres voces más |
| POLIZÓN | Tres premios escondidos juntos: salud completa, Fuerza ilimitada e invencibilidad |
| DENTRO DEL PALACIO | Obi-Wan tiene una frase si muere la guía y otra si muere el soldado herido |
| UNA REINA EN PELIGRO | El civil que te da granadas habla (solo con el disco de EE. UU.) |
| EL JEFE TUSKEN | Se oye al público de Tusken |
| CAUTIVOS DE LA FEDERACIÓN | Tres avisos de Asha por radio, una frase del jefe del pelotón y seis pilotos que corren hacia la salida y lo celebran |
| ¡ENCALLADOS! | Primera parte: Asha explica por qué hay que destruir los radares, un soldado de Naboo más se une al ataque del patio, cuatro rehenes te dan las gracias y un droide ordena disparar a los prisioneros. Segunda parte: un cañón de la terraza te dispara |
| AYUDA VALIOSA | El jefe del pelotón te pide por radio que protejas a sus hombres |

Las voces recuperadas no llevan subtítulos. Con un disco doblado suenan dobladas, menos la del droide, que está en inglés en todos. Con los discos español, francés, alemán e italiano faltan tres detalles pequeños de una misión.

### 4. El menú secreto de pruebas

LucasArts lo usaba para probar el juego. Durante una misión, pulsa **las dos palancas a la vez medio segundo** (en teclado, Mayús izquierda + Ctrl izquierda); lo mismo lo cierra. Se maneja con la cruceta o la palanca izquierda; **A** elige y **B** vuelve atrás. El juego casi se para mientras está abierto.

- **DEBUG:** `d_nodamage` te hace invencible; `timescale` cambia la velocidad del juego.
- **SCRIPT COMMANDS:** matar o revivir a Obi-Wan, o fallar la misión.
- **TEST OBJECTS:** pone personajes y objetos delante de ti.
- **TEST LEVELS:** `demo1` es contra Mace Windu, `demo2` contra el jefe Tusken y `demo3` contra Darth Maul, con frases propias. Otros, como `zoo` o `funhouse`, no están en el disco y no cargan.
- Un apartado se llama de verdad **«NO ONE USES THIS MENU»** («nadie usa este menú»).

Es una herramienta interna: no se han probado todas las entradas, y algunas pueden cerrar o romper la partida. Usa un perfil de jugador aparte.

### 5. Un secreto del juego normal

En POLIZÓN, la sala de control tiene un globo holográfico de Naboo. Pulsa los cuatro botones pequeños de las pantallas y se apaga. No hace falta activar nada.

### 6. Notas de los programadores

Están dentro de los archivos de las misiones y no se ven al jugar:

- *«Crouching sniper (hidden dragon)»*: un francotirador agachado de EL INFORMADOR, por la película «Tigre y dragón».
- *«Added by Chris because Xiang forgot»* («lo añadió Chris porque a Xiang se le olvidó»): en dos misiones.
- *«hey Darren and Brendan. Thanks for the work on the script.»*: les da las gracias y les pide que cierren los comentarios con barras, por los colores de su editor.
- *«This probably shouldn't loop, but it's so much fun!»* («seguramente no debería repetirse, ¡pero es divertidísimo!»): rocas que caen sin parar en un nivel de pruebas.
- Un enemigo se quedó fuera *«because Jar Jar's DSC is gone»*: dependía de un archivo de Jar Jar que ya no existía.
- `TheVoiceOfGod` («la voz de Dios») es Asha por radio, y `TerminateGod` la hace callar si muere Obi-Wan.
- `WaxOnWaxOff` («dar cera, pulir cera») enciende y apaga las cascadas; `ObiMoonWalk` lleva andando a Obi-Wan a su punto de salida.
- `Tea Party` («la hora del té»): dos droides de combate charlando, de una versión antigua.

### 7. Lo que no se puede recuperar

Una misión entera, *The Gauntlet*, y una escena en el Lugar Sagrado: quedan sus instrucciones, pero los escenarios no están en el disco. También hay 484 voces grabadas que el juego no usa. Han vuelto doce, porque en los archivos se ve en qué momento iban.

### 8. Configurador

- Página nueva **Secretos** con todo lo anterior, en los cinco idiomas.
- Enlaces a ModDB, YouTube, Instagram, Ko-fi, Patreon y GitHub bajo el menú, y el número de versión arriba.
- Los textos que seguían en inglés o español ya están traducidos al francés, alemán e italiano.

### 9. Sin probar todavía

- Las partes y voces recuperadas se han comprobado una a una, no jugando el juego entero con ellas activadas.
- Las doce voces solo se han oído con el disco de EE. UU. Las versiones francesa, alemana e italiana no se han jugado enteras.
- Todavía puede haber bajones en ¡ENCALLADOS!, UNA REINA EN PELIGRO, DARTH MAUL y RESCATE EN TATOOINE.

### Apoyo y enlaces

Todo es gratis. Apoyar es voluntario: [Patreon](https://www.patreon.com/The128ReBits) · [Ko-fi](https://ko-fi.com/the128rebits)

[YouTube](https://www.youtube.com/@The128ReBits) · [Instagram](https://www.instagram.com/the128rebits) · [ModDB](https://www.moddb.com/mods/star-wars-obi-wan-native-pc-port)

Hecho sobre el trabajo de soltros, sp00nz, el proyecto xemu y el renderer de TooTawersRecomp.
