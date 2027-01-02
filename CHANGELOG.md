# Journal des modifications

Ce fichier recense les évolutions notables de RavenCore. Son format suit [Keep a Changelog](https://keepachangelog.com/fr/1.1.0/) et le projet applique le [versionnage sémantique](https://semver.org/lang/fr/). Avant la version 1.0, une version mineure peut changer l'API ou le format des états instantanés : chaque changement de ce type est signalé ici.

## Non publié

## 0.20.0 - 2027-01-02

Cette version ajoute **Raven3DS**, le cœur Nintendo 3DS de RavenCore, écrit d'après la documentation publique, en aperçu. Raven3DS, RavenN64 et RavenNDS n'entrent pas encore dans les archives de la release : leurs cœurs Libretro restent les artefacts `ravenemu-n3ds-preview-*`, `ravenemu-n64-preview-*` et `ravenemu-nds-preview-*` de la CI. L'API C et C++ ne change pas, ni les formats d'état GB/GBC, GBA, NDS et Nintendo 64.

### Ajouté

- **Cœur Nintendo 3DS, premières étapes** (`cores/n3ds/`, [plan](docs/3ds_plan.md)) : écrit pour RavenCore, sans code ni donnée d'un autre émulateur, sans clé de console et sans fichier système de Nintendo. De petits programmes amateurs y tournent, en texte, en 3D et avec du son ; un seul jeu du commerce a été essayé, et plusieurs services manquent. Il n'a pas d'API C.
  - **Raven3DS, cœur Libretro d'essai** (`ravenemu_n3ds_libretro`) : à essayer dans RetroArch, sans BIOS ni fichier système. Il n'est pas dans les archives publiées ; la CI en fait un aperçu à part (`ravenemu-n3ds-preview-*`). Image des deux écrans, son, commandes, stylet, sauvegarde `.srm`, états instantanés, codes de triche, langue, région et mode des processeurs.
  - **Processeur** : ARMv6K dans le CPU ARM commun, et l'unité flottante VFP11. Comparés à `qemu-arm` sur 425 000 instructions au hasard, sans différence.
  - **Recompilation pour ARM64** : sur un téléphone ou un ordinateur ARM 64 bits, le programme est traduit en code de l'appareil au lieu d'être interprété. Le déroulement reste le même, à l'instruction près ; une option de Raven3DS revient à l'interpréteur. Ailleurs, le cœur interprète toujours.
  - **Tracé 3D sur plusieurs fils** : jusqu'à quatre fils de l'appareil se partagent l'image, qui reste la même au bit près. Sur les exemples publics les plus chargés, l'image vient environ trois fois plus vite qu'avec un seul.
  - **Fichiers** : `.3dsx`, et `.3ds`, `.cci` ou `.cxi` déjà déchiffrés. Un fichier chiffré est refusé avec un message clair.
  - **Système réécrit** : fils et priorités, synchronisation, mémoire, une quarantaine d'appels système et trente familles de services. Internet, jeu local, amis, téléchargements et infrarouge répondent comme sur une console hors ligne ; StreetPass garde les boîtes et les messages des jeux, sans jamais croiser personne ; le micro n'entend que du silence, les caméras ne voient que du noir et aucune figurine n'est lue.
  - **Retour au début d'un jeu** : un jeu qui se relance lui-même repart d'une console neuve, avec sa sauvegarde et le message qu'il s'est laissé, sans que le joueur ait à redémarrer. Les commandes des premières versions du système, que gardent les anciens jeux, sont là aussi.
  - **Circle Pad Pro** : le stick droit, L2 et R2 deviennent le second stick, ZL et ZR de l'accessoire, dans les jeux prévus pour lui. Une option le débranche.
  - **Premier jeu du commerce** : il démarre, se joue et sauvegarde. Il a fallu corriger l'état de la police du système, le nombre de zones du son, la taille de la sauvegarde, cinq réglages de la console, dont ceux du relief, et le lien entre le programme et ses modules de code. Il reste trop lent dans ses scènes les plus chargées ([plan](docs/3ds_plan.md)).
  - **Tracé 3D allégé** : dans ce jeu, une image entière demande environ 2,3 fois moins de temps, et reste la même au bit près. Sommets et pixels se calculent par seize, et ce que rien ne lit n'est plus calculé.
  - **Modules de code** (« ldr:ro », fichiers `.cro`) : beaucoup de jeux chargent leur programme par morceaux. Le cœur les place, corrige leurs adresses et les lie entre eux, d'après 3dbrew ; ils sont recompilés comme le reste.
  - **Clavier à l'écran, messages d'erreur et choix de Mii**, dessinés par le cœur : au stylet ou à la manette, en azerty si la console est en français. Le clavier suit les règles de saisie que le jeu fixe.
  - **Police du système** dessinée pour RavenCore, celle de Nintendo n'étant pas fournie : latin accentué, cyrillique et symboles, sans japonais, chinois ni coréen.
  - **Écrans** par tampon d'image, boutons, stick et stylet.
  - **Sauvegardes et carte SD** : fichiers et dossiers en mémoire, que l'hôte garde d'une partie à l'autre.
  - **États instantanés** : la console entière, avec sa sauvegarde et sa carte SD. Un état abîmé, ou d'un autre programme, est refusé sans toucher à la partie. Repris, il donne la même image et le même son, que les processeurs soient recompilés ou interprétés.
  - **Codes de triche** Action Replay 3DS (Gateway, GateShark, Rosalina), depuis le menu de RetroArch. Un code refusé dit pourquoi. Leur format vient de la liste publique de CTRPluginFramework et de l'étude de 11 649 codes publics ; aucun n'a encore été essayé en jeu.
  - **RetroAchievements** : pas encore possible, le site n'ayant pas ouvert la 3DS. Raven3DS donne déjà à RetroArch la mémoire du jeu, à une adresse qui ne change ni au redémarrage ni à la reprise d'un état.
  - **Image 3D** (PICA200) : listes de commandes, programmes de sommets et de géométrie, textures, lumière par pixel, texture procédurale, combineurs, brouillard en table ou en droite, ombres portées, profondeur, mélange et transferts d'image. Le gaz manque.
  - **Images de vidéo** : le convertisseur Y2R, de la luminance et de la chrominance vers l'écran ou une texture.
  - **Son** : le travail du processeur sonore, réécrit sans son microprogramme. Vingt-quatre voix, PCM 8 et 16 bits et ADPCM, tampons enchaînés ou en boucle, interpolation, filtres, volumes et mélange. Les effets manquent. L'ancien service sonore (CSND) joue aussi ses trente-deux canaux : PCM, IMA-ADPCM, créneaux et bruit.
  - Tests : `ravenemu_arm_v6`, `n3ds_raven_float`, `n3ds_raven_memory`, `n3ds_raven_cartridge`, `n3ds_raven_kernel`, `n3ds_raven_services`, `n3ds_raven_display`, `n3ds_raven_transfer`, `n3ds_raven_shader`, `n3ds_raven_shader_batch`, `n3ds_raven_geometry`, `n3ds_raven_raster`, `n3ds_raven_drawing`, `n3ds_raven_texture`, `n3ds_raven_lighting`, `n3ds_raven_procedural`, `n3ds_raven_storage`, `n3ds_raven_files`, `n3ds_raven_sound`, `n3ds_raven_network`, `n3ds_raven_microphone`, `n3ds_raven_font`, `n3ds_raven_applets`, `n3ds_raven_video`, `n3ds_raven_direct_sound`, `n3ds_raven_offline`, `n3ds_raven_camera`, `n3ds_raven_assembler`, `n3ds_raven_recompiler`, `n3ds_raven_state`, `n3ds_raven_cheats`, `n3ds_raven_modules`, `n3ds_raven_shadows`, `n3ds_raven_street_pass`, `n3ds_raven_jump`, `n3ds_raven_circle_pad`, `ravenemu_state_archive`, `ravenemu_action_replay`, `libretro_n3ds_screens` et `libretro_smoke_n3ds`.

### Corrigé

- **Nintendo 64, calcul flottant** : deux cas rares, près du plus grand nombre représentable. En arrondi vers zéro ou vers l'intérieur, un résultat à peine trop grand signalait un débordement à tort ; et une somme voisine de cette limite pouvait être fausse d'une unité dans les arrondis dirigés. Test : `n64_raven_float`.

### Compatibilité des états instantanés

- **Nintendo 3DS** : premier format publié.
- **GB/GBC, GBA, NDS et Nintendo 64** : formats inchangés depuis la 0.19.0.

## 0.19.0 - 2026-12-27

Cette version ajoute **RavenN64**, le cœur Nintendo 64 de RavenCore, écrit d'après la documentation matérielle publique, en aperçu. Elle rend aussi **RavenNDS** environ trois fois moins coûteux et corrige sa 3D, son mélange des calques et son volume sonore. RavenNDS et RavenN64 n'entrent pas encore dans les archives de la release : leurs cœurs Libretro restent les artefacts `ravenemu-nds-preview-*` et `ravenemu-n64-preview-*` de la CI. L'API C ne change pas ; en C++, `gbc::GamePak` s'ajoute. Les formats d'état GB/GBC, GBA et NDS ne changent pas.

### Ajouté

- **RavenN64, cœur Libretro d'essai de la Nintendo 64** (`ravenemu_n64_libretro`) : à essayer dans RetroArch, sans BIOS ni firmware. Il n'est pas dans les archives publiées ; la CI en fait un aperçu à part, comme pour RavenNDS.
  - ROMs `.z64`, `.n64` et `.v64`, image jusqu'à 640 × 576 montrée en 4/3, son à 48 000 Hz, NTSC et PAL, quatre manettes, vibration, états instantanés.
  - A et B sont en bas et à gauche du RetroPad, Z sur L2. Les boutons C sont sur le stick droit, et aussi sur A, X, R2 et Select.
  - Options : l'accessoire de chaque manette et le micro (en jeu), la puce de sauvegarde et l'Expansion Pak (au chargement).
  - **RetroAchievements** et **codes GameShark** ; le bouton de l'appareil GameShark est sur L3.
  - **Transfer Pak** : le jeu et une à quatre cartouches Game Boy, par « Charger un contenu ». Chaque cartouche garde sa sauvegarde, au format de RavenGBC.
  - **Micro** des jeux à commande vocale : celui de l'appareil. Sans micro, R3 et la croix choisissent un mot.
  - **Disques 64DD** (`.ndd`), seuls ou avec une cartouche. La mémoire du lecteur (`64DD_IPL.bin`) est facultative.
  - Un seul jeu du commerce y a été essayé, sur ses premières minutes : il s'y joue, avec son image, son son et sa sauvegarde. Les accessoires, le micro et le 64DD n'ont servi à aucun vrai jeu.
  - Tests : `libretro_smoke_n64`, `_transfer`, `_voice` et `_disk`, sur des cartouches et un disque écrits pour eux.
- **Cœur Nintendo 64 : accessoires, codes et disques** ([plan](docs/n64_plan.md)).
  - **Codes GameShark** (`cheats/`) : écritures, conditions, répétitions, bouton de l'appareil, écritures d'avant le démarrage.
  - **Horloge de cartouche** (« Dōbutsu no Mori ») : elle suit l'heure de l'appareil, et le jeu peut la régler.
  - **Transfer Pak**, sur les cartouches du cœur GB/GBC : `gbc::GamePak` donne une cartouche sans sa console.
  - **Appareil à commande vocale** (`serial/voice_unit`, `voice/`) : son protocole, et une reconnaissance de mots anglais et japonais écrite pour RavenCore. Sur des voix de synthèse et 60 mots possibles, le bon mot est le premier dans environ 84 % des cas.
  - **Lecteur 64DD** (`disk/`) : registres, commandes, horloge, lecture et écriture, deux formats d'image, démarrage avec ou sans la mémoire du lecteur. Le plan liste ce que RavenCore suppose, faute de source publique.
  - Tests : `n64_raven_cheat`, `n64_raven_clock`, `n64_raven_transfer_pak`, `n64_raven_voice`, `n64_raven_voice_unit`, `n64_raven_disk` et `n64_raven_disk_drive`.
- **Cœur Nintendo 64 : sauvegardes, son et états instantanés** ([plan](docs/n64_plan.md)).
  - **Sauvegardes** : EEPROM de 4 et 16 Kbit, SRAM jusqu'à quatre bancs, FlashRAM, quatre Controller Paks déjà formatés et l'horloge de la cartouche, dans un seul fichier de 264 224 octets. La puce se reconnaît à la façon dont le jeu lui parle, à une courte liste de jeux ou à l'en-tête des jeux amateurs ; une option permet de la choisir.
  - **Accessoires des manettes** : Controller Pak et Rumble Pak, avec leurs sommes de contrôle.
  - **Son** : ramené à 48 000 Hz quelle que soit la cadence du jeu, sans couture entre deux tampons, en calcul entier.
  - **États instantanés** : format « RVNS » version 3, 9,7 Mo avec l'Expansion Pak, sauvegardes comprises. Un état abîmé, tronqué ou d'une autre ROM est refusé.
  - Tests : `n64_raven_save`, `n64_raven_accessory`, `n64_raven_audio` et `n64_raven_state`.
- **Cœur Nintendo 64, trois premières étapes** (`cores/n64/`) : écrit pour RavenCore, sans code ni donnée d'un autre émulateur et sans ROM de la PIF. Il n'a pas encore d'API C.
  - **VR4300** : instructions entières de 32 et 64 bits, branchements, accès mal alignés, LL et SC, TLB, exceptions, compteur. Flottants simples et doubles dans les quatre arrondis, avec leurs causes d'exception.
  - **Console** : RDRAM de 4 ou 8 Mio, bus, cartouche dans ses trois ordres d'octets, copies de la cartouche et du RSP, interruptions, manettes, tampons audio, image de 16 et 32 bits, entrelacée ou non, NTSC et PAL.
  - **Démarrage direct** : l'état que laisse la PIF, puis le programme de démarrage de la cartouche.
  - **RSP** : unité scalaire et unité vectorielle complètes (produits et cumuls sur 48 bits, sommes, comparaisons, bornes, inverses, décodage MPEG, tous les accès vectoriels), pas à pas, copies DMA à adresses doublées, registres partagés avec le processeur. Les huit voies sont calculées ensemble sur l'hôte ; la table des inverses est calculée à la compilation.
  - **RDP** (`ppu/raster/`) : rendu logiciel complet. Rectangles et triangles, effacement et copie, couverture des bords et lissage, profondeur, textures dans tous leurs formats avec palettes, filtre, perspective et niveaux de détail, combineur en un ou deux cycles, mélange, brouillard, trames, images de 8, 16 et 32 bits. Listes en RDRAM ou en DMEM, interruption de fin après la durée estimée du tracé.
  - L'image est prise après sa dernière ligne affichée, et non en fin de trame. Le programme du RSP voit avancer les adresses de ses copies DMA.
  - En local, 73 des 129 ROMs d'essai de Peter Lemon pour le RDP donnent la même image que celle publiée avec elles. Pour 44 des 56 autres, un réglage de la ROM a changé depuis la publication de l'image : remis à sa valeur d'alors, elles sont identiques. Le plan détaille les 12 dernières et les règles encore simplifiées.
  - Un point coûte de 34 à 109 ns sur la machine de développement selon le tracé. Trois couches filtrées sur tout l'écran prennent une trame entière, d'où les tracés sur d'autres fils (voir « Modifié »).
  - En local, 92 des 122 ROMs d'essai de Peter Lemon donnent la même image que celle publiée avec elles ; le plan explique les 30 autres. Pour le RSP, 39 sur 56 ; le plan explique les 17 autres. Une trame coûte de 5 à 10 ms de processeur sur la machine de développement, et jusqu'à 6 ms de RSP ; rien n'a été mesuré sur un téléphone.
  - Tests : `n64_raven_cpu`, `n64_raven_tlb`, `n64_raven_float`, `n64_raven_memory`, `n64_raven_machine`, `n64_raven_signal`, `n64_raven_vector`, `n64_raven_vector_memory`, `n64_raven_display`, `n64_raven_raster` et `n64_raven_texture`, sur des programmes et des listes écrits dans les tests.

- **3D NDS : anticrénelage** (DISP3DCNT bit 4, `ppu/raster/anti_aliasing.cpp`). GBATEK en donne le comportement : seuls les bords des polygones opaques sont adoucis, jamais les translucides ni l'intérieur ; les polygones d'un point disparaissent, les segments et fils de fer restent ; un bord marqué par le marquage des bords devient translucide (« alpha=16 or so »). GBATEK ne donne ni la couverture des bords ni le mélange : RavenCore applique donc son propre modèle, à comparer à une console.
  - La couverture (0 à 31) est calculée par le rasteriseur aux points des bords, que trace aussi le polygone voisin : les deux se partagent le point, ce qui évite les coutures dans un maillage. Les points de couverture nulle correspondent à ceux d'une console (polyrastertest).
  - Chaque point garde la surface opaque la plus proche sous lui, même tracée après lui et cachée par le test de profondeur. En fin d'image, le bord est mêlé à cette surface en proportion de sa couverture. Sur le plan d'effacement, seul son alpha baisse. Une ombre d'alpha 31 n'y entre pas : son pochoir ne suit que le test de profondeur.
  - Un point marqué par le marquage des bords prend une couverture de 16. L'ordre des passes de fin d'image devient : marquage des bords, anticrénelage, brouillard.
  - Ces tampons restent hors de l'état instantané, comme le pochoir : le format des états ne change pas. Ils ne sont alloués qu'au premier rendu avec anticrénelage.
  - En local, sur Pokémon Argent SoulSilver (le jeu active l'anticrénelage), 120 images depuis cinq états : de 700 à 1 800 points changent par image, le long des silhouettes du décor, des personnages et de la Poké Ball. Vitesse inchangée au village de Bourg Geon (120 images/s avec ou sans) ; `valgrind --tool=lackey` y compte 1,8 % d'instructions de plus sur 30 images.
  - Test : `nds_raven_anti_aliasing`, couverture des bords (diagonale, quart de point, bord entre deux points, carré, point, segment), mélange sur le plan d'effacement et sur une surface cachée tracée avant ou après, translucides, maillage sans couture, marquage des bords, ombre d'alpha 31 et rendu par bandes.

### Modifié

- **Cœur Nintendo 64 environ 2,6 fois plus rapide** ([plan](docs/n64_plan.md)). Au premier essai sur un téléphone, un jeu du commerce tournait en dessous de sa vitesse. Sur la machine de développement, en moyenne sur huit scènes de ce jeu, une trame passe de 15,0 à 5,8 ms. Aucune mesure n'a encore été faite sur un téléphone.
  - **Tracés du RDP sur un ou deux autres fils** (`ppu/drawing_threads.hpp`, `ppu/drawing_partition.hpp`, `memory/drawing_claims.hpp`) : deux si l'appareil a au moins quatre cœurs, une ligne sur deux chacun. La machine n'attend que les tracés qui touchent à la mémoire qu'elle lit ou écrit.
  - **VR4300** : boucle courte pour les instructions courantes (`cpu/quick_run.cpp`), et boucles d'attente sautées d'un coup.
  - **RSP** : programmes décodés une fois, à l'écriture de l'IMEM ; copies DMA par rangées entières.
  - **Le bruit du RDP** dépend de la place du point et du numéro de la figure, et non plus de l'ordre des tracés. Les effets de neige et de tramage aléatoire changent donc d'aspect.
  - **États instantanés : version 3.** Ceux de la version 2 sont refusés.
  - Preuves, en local : 14 scènes de 150 trames et deux démarrages identiques octet pour octet avant et après (images, son, états), au bruit du RDP près ; même résultat avec zéro, un ou deux fils de tracé.
  - Tests : `n64_raven_quick_run` et `n64_raven_drawing` (nouveaux), tracés au hasard avec zéro, un et deux fils pendant que la machine lit et écrit la mémoire. ThreadSanitizer ne signale rien sur `n64_raven_drawing` et `n64_raven_machine`.

- **RavenNDS environ trois fois moins coûteux**, avec les mêmes images, le même son et les mêmes états. En local, sur Pokémon Argent SoulSilver, 14 parties et 6 200 images sont identiques octet pour octet avant et après. Instructions exécutées par image (`valgrind --tool=callgrind`, en millions) :

  | Scène | Fil principal avant | Après | 3D avant | Après |
  | --- | --- | --- | --- | --- |
  | Village | 98,2 | 32,9 | 64,3 | 19,3 |
  | Village, un autre état | 95,8 | 30,5 | 54,9 | 17,3 |
  | Combat | 51,5 | 8,9 | 7,2 | 1,5 |
  | Introduction | 72,7 | 20,2 | 20,5 | 8,3 |

  Le fil principal décide de la vitesse. Aucune mesure n'a encore été faite sur un téléphone.
  - **Processeurs** (`cores/common/arm/`, `memory/`) : instructions décodées à la compilation, boucle d'exécution sans détour, chemins directs vers la RAM principale et la DTCM, blocs de mots pour `LDM`, `STM`, `PUSH` et `POP`.
  - **Matériel** : timers, ordonnanceur, FIFO et DMA de géométrie ne calculent plus que ce qui change.
  - **2D et 3D** : lignes composées et tracées entières plutôt que point par point.
  - **Ce qui n'a pas changé n'est pas redessiné** (`machine/drawn_lines.hpp`, `ppu/raster/render_thread.hpp`) : beaucoup de jeux tournent à 30 images/s, et la moitié de leurs images répètent la précédente.
  - **Lignes 2D sur leur propre fil** (`ppu/line_thread.hpp`), et **deux fils pour la 3D** si l'appareil a au moins quatre cœurs. La machine attend les lignes confiées avant toute écriture qu'elles pourraient lire. Sur une scène de test faite presque toute de 3D, le second fil passe de 69 à 119 images/s.
  - L'option « Rendu 3D sur un second fil » devient **« Image sur d'autres fils »** ; sa clé, `ravenemu_nds_render_thread`, ne change pas.
  - Tests : `nds_raven_drawn_lines` (réutilisation, écritures en milieu d'image), `nds_raven_direct_access` (chemins directs et blocs de mots), file des commandes dans `nds_raven_geometry`, bandes tracées dans le désordre dans `nds_raven_anti_aliasing`. ThreadSanitizer ne signale rien sur `nds_raven_drawn_lines` et `nds_raven_render_thread`.

- **RavenNDS : boucle des processeurs plus directe**, avec les mêmes images, le même son et les mêmes états. En local, sur Pokémon Argent SoulSilver, une image coûte de 3 à 4 % d'instructions de moins (`valgrind --tool=callgrind`, 3D et 2D comprises), dont environ 6 % de moins sur le fil principal. Rien n'a été mesuré sur un téléphone.
  - La ligne d'IRQ ne se relit plus avant chaque instruction : quand elle change, le contrôleur d'interruptions arrête la tranche en cours, et l'IRQ part avant l'instruction suivante, comme avant. `MSR` et les retours d'exception font de même quand ils permettent une IRQ en attente.
  - Une boucle par état du processeur, ARM ou Thumb, au lieu d'un choix à chaque instruction.
  - L'ordonnanceur ne cherche la date la plus proche que si elle sert ; la racine carrée se calcule d'un coup, exacte autour des carrés parfaits jusqu'à 2^64 - 1.
  - Preuves, en local : 14 parties identiques octet pour octet, 80 millions d'instructions tirées au hasard au même résultat que l'ancien interpréteur (ARMv4T et ARMv5TE), 8 parties au hasard de 3 200 images finies dans le même état.
  - Tests : `nds_raven_interrupt` (nouveau), instant des IRQ sur les deux processeurs ; ordonnanceur et racine carrée dans `nds_raven_hardware`.

### Corrigé

- **CI : les ROMs de test publiques restent en cache.** Trois passages ont échoué avant toute compilation, parce que leur serveur répondait 503. Le cache de GitHub Actions garde les 15 ROMs GBA et l'archive GB/GBC (4,7 Mo), et leur SHA-256 est vérifié à chaque passage. Elles ne sont toujours pas dans le dépôt.
- **3D NDS : `BOX_TEST` répond vraiment** (`ppu/geometry/polygon_assembler.cpp`). Un jeu demande ainsi si un objet est à l'écran avant de le dessiner ; RavenCore répondait toujours oui. Les six faces de la boîte passent maintenant par le même découpage que les polygones (GBATEK, « DS 3D Tests »). Une boîte qui contient tout le volume de vue est « dehors », comme l'écrit GBATEK.
  - GXSTAT bit 0 reste levé tant qu'un test attend dans le FIFO : à 0 trop tôt, le jeu lisait la réponse du test d'avant.
  - En local, sur Pokémon Argent SoulSilver, 40 à 70 % des tests répondent « dehors » au village, sur la route et au laboratoire : ces objets ne sont plus envoyés, et une image compte environ 2 % d'instructions de moins (`valgrind --tool=callgrind`).
  - Sur 48 états et 8 images chacun, 46 parties sont identiques point pour point. Les autres écarts, comme ceux des 14 parties de 300 images, viennent d'un jeu qui avance un peu plus vite : un texte ou un défilement en avance d'une image. Aucun objet ne manque.
  - Le format des états ne change pas.
  - Tests : `nds_raven_geometry` (chaque face, chaque axe, tailles négatives, boîte englobante, mur au large d'un coin, plan lointain, faces d'un point, test en file) et `nds_raven_state` (test en file dans un état relu). Chaque règle retirée fait échouer un test.
- **2D NDS : la 3D translucide se mélange au décor sans être désignée** (`ppu/compositor.cpp`). RavenCore attendait que BLDCNT désigne BG0 en première cible. Or Pokémon SoulSilver règle BLDCNT à `3F40h` en combat, sans première cible, et compte sur ce mélange : le halo de la montée de niveau sortait en disque bleu opaque, les étincelles des attaques et les herbes d'entrée en combat ne s'estompaient pas. Un point 3D d'alpha 1 à 30 se mélange maintenant dès qu'une seconde cible est dessous, dans tous les modes de BLDCNT.
  - Il se mélange aussi là où une fenêtre interdit les effets : GBATEK cite cette règle sans en être sûr, et aucun relevé sur console ne la confirme ici.
  - Un point opaque (alpha 31) le reste. En première cible, il prenait 1/16 de la couleur du dessous.
  - En local, sur 14 parties et 6 200 images, 190 images changent, toutes pendant une attaque ou une entrée en combat.
- **Son NDS : table du volume du BIOS** (`bios/sound_tables.hpp`, SWI 1Ch). RavenCore calcule cette table, et devinait où elle change de multiplicateur. Entre −24 et −18 dB, elle restait bloquée à 127 au lieu d'aller de 32 à 63 : ces notes sortaient jusqu'à 12 dB trop fort, les fins de notes remontaient et le mélange saturait plus souvent. Dans un combat de Pokémon SoulSilver, 45 % des réglages de volume tombaient dans cette zone.
  - Les trois seuils (index 483, 603 et 663) sont ceux que le pilote de son du jeu écrit dans SOUNDxCNT, relevés à l'index près avec une table témoin.
- Tests : `nds_raven_hardware`, mélange du calque 3D (modes, fenêtre, point opaque, sans seconde cible) et chaque entrée de la table du volume.
- **3D NDS : les lignes suivent les pentes de la console** (`ppu/raster/edge_slope.hpp`). Les segments sortaient environ deux fois trop épais, et les fils de fer en pointillés sur les pentes douces. GBATEK ne donne pas la règle : RavenCore la déduit de relevés publics faits sur une console ([docs/nds_test_roms.md](docs/nds_test_roms.md)), sans en reprendre ni le code ni les données.
  - Segments : sommet du bas exclu, un point par ligne de l'écran ou des paliers sans recouvrement, et rien hors de l'écran au lieu d'un point ramené au bord. Les 198 404 segments relevés sont identiques, contre 1 092 avant.
  - Fils de fer : chaque bord est d'un seul tenant.
  - Un quadrilatère replié sur lui-même est rempli, au lieu d'être pris pour une ligne.
  - En local, sur Pokémon Argent SoulSilver, 120 images depuis neuf états : jusqu'à 1 181 points changent au laboratoire (murs et meubles vus par la tranche), 0 à 274 en extérieur, aucun en combat ni dans l'introduction. Le tracé des polygones compte 3 à 47 % d'instructions de moins selon la scène (`valgrind --tool=lackey`) : une ligne ne se calcule plus en entier pour chaque bande. Le format des états ne change pas.
  - Test : `nds_raven_edge_slope` (nouveau), règle des pentes, segments, bandes et fils de fer. Chaque règle retirée fait échouer le test.
- **3D NDS : les bords des polygones pleins suivent ceux de la console** (`ppu/raster/polygon_outline.cpp`). Des colonnes d'un point dépassaient à droite des objets, et des contours étaient troués. GBATEK ne donne que l'idée de la règle : RavenCore déduit le détail des captures de polyrastertest ([docs/nds_test_roms.md](docs/nds_test_roms.md)), sans en reprendre ni le code ni les données.
  - Un bord compris ou non dans le polygone dépend de sa pente, de son côté et de la dernière ligne. Les polygones croisés, horizontaux ou vus par la tranche ont leur règle.
  - Le sens des sommets vient des trois premiers, avant l'arrondi à l'écran : il décide aussi des faces cachées. Un petit polygone ne change donc plus de face à cause de l'arrondi.
  - 69 captures sur 70 sont identiques, contre 18 avant ; 8 points faux au lieu de 2 683.
  - L'anticrénelage couvre maintenant tous les points d'un bord en pente douce, pas seulement celui du milieu de la ligne.
  - En local, sur Pokémon Argent SoulSilver, 180 à 1 600 points changent par image dans six scènes en 3D, le long des contours ; en combat, 4 images changent sur 900. Son inchangé sur 14 parties. Le format des états ne change pas.
  - Coût : 2 % d'instructions de plus par image dans le village, 5 % dans l'introduction (`valgrind --tool=callgrind`). La console trace plus de points sur les polygones très fins.
  - Test : `nds_raven_polygon_fill` (nouveau), lignes calculées à la main pour chaque règle, attributs des bords en pente douce et bandes ; sens des sommets dans `nds_raven_polygons`. Chaque règle retirée fait échouer un test.
- **3D NDS : deux translucides du même identifiant ne se mêlent plus deux fois.** GBATEK (« Anti-Aliasing ») rappelle que le même identifiant de polygone (POLYGON_ATTR bits 24-29) empêche normalement de mêler deux fois un point translucide. RavenCore les mêlait l'un sur l'autre. Chaque point garde désormais l'identifiant du dernier point translucide dessiné : un point translucide du même identifiant n'y est plus dessiné, avec ou sans mélange, et un point opaque l'efface. Les ombres gardent leur propre règle. Ce tampon reste hors de l'état instantané, comme le pochoir : le format des états ne change pas.
  - En local, sur Pokémon Argent SoulSilver, 120 images depuis huit états : une centaine de points changent au village de Bourg Geon (raccords des traînées de vent et de l'eau), 34 sur la machine du choix du starter, 5 à 11 au laboratoire et sur la Route 29, aucun en combat.
  - Test : `nds_raven_render`, deux translucides superposés, du même identifiant ou non, avec et sans mélange, sur deux images de suite. Les tests qui superposaient deux translucides pour vérifier la profondeur ou le tri leur donnent des identifiants différents.

### Compatibilité des états instantanés

- **Nintendo 64** : premier format publié, la version 3. Les versions 1 et 2 n'ont existé que dans les aperçus de la CI, et sont refusées.
- **GB/GBC, GBA et NDS** : formats inchangés depuis la 0.18.0.

## 0.18.0 - 2026-12-18

Cette version ajoute **RavenNDS**, le cœur Nintendo DS de RavenCore, écrit d'après GBATEK, en aperçu, et le CPU ARM commun sur lequel il tourne. RavenNDS n'entre pas encore dans les archives de la release : ses cœurs Libretro restent les artefacts `ravenemu-nds-preview-*` de la CI, et RavenEmu 1.2.0 l'embarque. L'API C et C++ ne change pas. Les états GB/GBC passent au format 13, seulement pendant le câble distant, et le format GBA ne change pas : voir « Compatibilité des états instantanés ».

### Ajouté

- **CPU ARM commun** (`cores/common/arm/`), écrit pour RavenCore d'après GBATEK. Ce premier morceau du futur cœur NDS sert à ses deux processeurs :
  - l'ARMv4T (ARM7TDMI) et l'ARMv5TE (ARM946E-S), en ARM et en Thumb ;
  - les instructions de l'ARMv5TE : `BLX`, `CLZ`, l'arithmétique saturée, les multiplications 16 bits, `LDRD`, `STRD`, `PLD`, `BKPT` ;
  - les écarts entre les deux architectures : alignements de `LDRH` et `LDRSH`, réécriture de la base des `LDM` et `STM`, liste vide, changement d'état par `LDR`, `LDM` et `POP` vers PC ;
  - les exceptions, la ligne IRQ, les accès aux coprocesseurs et les appels au BIOS pris par l'hôte.

  Le bus compte le coût des accès, rechargement du pipeline compris après un saut (B : 2S + 1N). Les cycles internes suivent ceux de l'ARM7 ; ceux de l'ARM9 restent à mesurer. Le cœur GBA garde son propre CPU : son passage sur ce CPU commun sera un refactor à part, prouvé octet pour octet.
- Test : `ravenemu_arm_cpu`, des programmes ARM et Thumb assemblés par llvm-mc, exécutés sur les deux architectures.
- **Cœur NDS, fondations** (`cores/nds/`, cible `nds_raven_core`), écrit pour RavenCore d'après GBATEK. Il n'a encore ni API publique, ni cœur Libretro, ni image. Il comprend :
  - **la machine** : l'ARM9 et l'ARM7 avancent par tranches d'au plus 64 cycles système, jusqu'au prochain événement ;
  - **la mémoire** : RAM principale, WRAM partagée selon WRAMCNT, WRAM de l'ARM7, palettes, OAM et slot GBA vide ;
  - **les deux bus**, avec les temps d'accès de GBATEK pour le code et les données ;
  - **CP15** : identifiants, contrôle, ITCM et DTCM, mise en attente ;
  - **les périphériques** : interruptions des deux CPU, IPC (IPCSYNC et FIFO), diviseur et racine carrée, timers, balayage de l'écran (DISPSTAT, VCOUNT, IRQ), clavier, POSTFLG, HALTCNT ;
  - **le démarrage direct** : en-tête vérifié (CRC, zones de chargement), binaires chargés, RAM préparée comme par le BIOS et le firmware. Une ROM dont la zone sécurisée est chiffrée est refusée ;
  - **un BIOS HLE** : vecteurs d'exception écrits pour RavenCore, et les SWI `WaitByLoop`, `IntrWait`, `VBlankIntrWait`, `Halt`, `Sleep`, `CustomHalt`, `Div`, `Sqrt`, `CpuSet`, `CpuFastSet`, `GetCRC16`, `IsDebugger`. Aucun BIOS ni firmware de Nintendo n'est nécessaire ni inclus.

  Pas encore modélisés : la vidéo (VRAM, moteurs 2D et 3D), le son, la DMA, le protocole de cartouche et ses sauvegardes, le firmware, l'écran tactile, l'horloge, la Wi-Fi, les caches de l'ARM9 (comptés comme des succès quand CP15 les active).
- Tests : `nds_raven_hardware`, les composants un à un ; `nds_raven_machine`, une ROM écrite pour le test. Ses deux CPU s'échangent une valeur par IPC, divisent, l'un par le diviseur matériel, l'autre par `Div`, et l'ARM9 compte les images par interruption de V-Blank.
- **Cœur NDS, premier affichage** :
  - **VRAM** : les neuf banques (656 Kio), projetées par VRAMCNT_A à VRAMCNT_I selon la table de GBATEK, sur le LCDC, les fonds et objets des deux moteurs et l'ARM7. Deux banques superposées se lisent combinées et s'écrivent ensemble. Palettes, VRAM et OAM ignorent les écritures de 8 bits, sauf la VRAM donnée à l'ARM7 ;
  - **moteurs 2D A et B** : affichage éteint (blanc), normal et VRAM affichée telle quelle (mode 2). Les fonds en mode texte ont 16 ou 256 couleurs, retournements, défilement, priorités et couleur de fond ;
  - **luminosité maîtresse**, et image des deux écrans en ARGB8888 (`Machine::frame`). POWCNT1 bit 15 choisit l'écran du moteur A ;
  - **réglages utilisateur du firmware** générés par RavenCore et recopiés à 0x027FFC80 au démarrage : version, pseudo « RavenEmu », langue française, calibration du tactile.

  Pas encore : fonds affines, étendus et bitmap, objets, fenêtres, effets, palettes étendues, 3D, affichage depuis la RAM principale.
- Tests : VRAM et moteur 2D dans `nds_raven_hardware`. `nds_raven_machine` vérifie l'écran : l'ARM9 remplit la banque A de rouge et l'affiche, et l'image du bas sort rouge.
- **Cœur NDS, DMA et décompressions du BIOS** :
  - **DMA** : quatre canaux par CPU (GBATEK, « DS DMA Transfers »), unités de 16 ou 32 bits, source et destination croissantes, décroissantes ou fixes, destination rechargée, répétition, IRQ de fin. Départs immédiat, au V-Blank et, pour l'ARM9, au H-Blank des lignes visibles. Les registres DMA0FILL à DMA3FILL servent aux remplissages. La DMA ne voit pas les TCM, et son CPU attend la fin du transfert ;
  - **BIOS HLE** : `BitUnPack` (10h), LZ77 et RL vers des octets (11h, 14h), filtres différentiels de 8 et 16 bits de l'ARM9 (16h, 18h).

  Pas encore : les autres départs de DMA (début d'affichage, cartouche, FIFO de géométrie, Wi-Fi), les décompressions par fonctions de rappel (12h, 13h, 15h).
- Tests : décompressions sur une mémoire factice (`nds_raven_hardware`). `nds_raven_machine` couvre la DMA : copie immédiate, remplissage, départ au V-Blank avec IRQ, écriture sous la DTCM qui va en RAM principale, DMA de l'ARM7.
- **Cœur NDS, objets (sprites)** des deux moteurs 2D (GBATEK, « DS Video OBJs ») :
  - les 128 objets de l'OAM, normaux ou affines, taille doublée comprise ;
  - 16 ou 256 couleurs, tuiles en correspondance 1D (pas réglé par DISPCNT) ou 2D ;
  - retournements, objets masqués ;
  - priorités : un objet passe devant les fonds de priorité égale ou moindre, et l'objet de plus petit numéro l'emporte entre deux objets.

  Pas encore : objets bitmap, fenêtre d'objets, transparence, mosaïque, palettes étendues, limite de points par ligne.
- Test : objets dans `nds_raven_hardware`. Il couvre un objet de 8 × 8, un objet retourné, un affine, un masqué, la hauteur de l'objet et sa priorité face à un fond.
- **Cœur NDS, fonds affines et bitmap** (GBATEK, « BG Mode », « LCD I/O BG Rotation/Scaling ») :
  - **fonds affines** de BG2 et BG3 : carte de 8 bits, tuiles de 256 couleurs, de 128 à 1024 points, avec ou sans répétition ;
  - **fonds étendus** : carte de 16 bits avec retournements, bitmap de 256 couleurs, bitmap en couleurs directes (bit 15 = point visible) ;
  - **grand bitmap** du mode 6, 512 × 1024 ou 1024 × 512, moteur A seul ;
  - **points de référence internes** : rechargés à la ligne 0 et à chaque écriture de BGxX ou BGxY, puis avancés de PB et PD à chaque ligne.

  Pas encore : palettes étendues des fonds, mosaïque.
- Test : fonds affines et bitmap dans `nds_raven_hardware`. Il couvre l'identité, avec et sans répétition, la mise à l'échelle par PA, l'avancée par PD, les bitmaps de 256 couleurs et en couleurs directes, et le grand bitmap.
- **Cœur NDS, fenêtres et effets de couleur** (GBATEK, « LCD I/O Window Feature », « LCD I/O Color Special Effects ») :
  - **fenêtres** WIN0, WIN1 et fenêtre d'objets, faite des objets du mode 2 : chacune choisit les fonds, les objets et les effets permis, l'extérieur aussi. GBATEK note que seuls 8 bits de la ligne sont comparés, que X2 = 0 vaut 256, et que X1 = X2 = 0 n'affiche rien ;
  - **effets** : transparence entre les deux calques visibles du dessus (EVA, EVB), éclaircissement et assombrissement (EVY), selon les cibles de BLDCNT ;
  - **objets semi-transparents** (mode 1), toujours mélangés au calque dessous quand celui-ci est une seconde cible.

  La composition se fait désormais point par point, dans l'ordre des priorités.
- Test : fenêtres et effets dans `nds_raven_hardware`. Il couvre WIN0, l'assombrissement, la transparence d'un fond sur la couleur de fond, et un objet semi-transparent sur un fond.
- **Cœur NDS, palettes étendues, objets bitmap et mosaïque** (GBATEK, « DS Video Extended Palettes », « DS Video OBJs », « LCD I/O Mosaic Function ») :
  - **palettes étendues des fonds** (DISPCNT bit 30) : 4 emplacements de 8 Kio dans E, F, G (moteur A) ou H (moteur B). Elles servent aux tuiles de 256 couleurs à carte de 16 bits, en mode texte ou étendu. BG0 et BG1 peuvent prendre les emplacements 2 et 3 (BGxCNT bit 13) ;
  - **palettes étendues des objets** (DISPCNT bit 31) : 16 palettes de 256 couleurs dans F, G (moteur A) ou I (moteur B) ;
  - ces banques sortent de l'espace du CPU, comme le décrit GBATEK ;
  - **objets bitmap** (mode 3) en couleurs directes, dont le bit 15 rend le point visible. Ils se lisent en correspondance 2D (bitmap source de 128 ou 256 points de large) ou 1D (pas de 128 octets, ou de 256 octets sur le moteur A) ;
  - **mosaïque** des fonds et des objets : chaque bloc prend le point de son coin haut gauche, sur la grille de l'écran. Les lignes d'un bloc d'un fond affine gardent le point de référence de sa première ligne.

  La valeur alpha de l'OAM des objets bitmap n'est pas appliquée : GBATEK la nomme sans en décrire l'effet.
- Test : palettes étendues, objets bitmap et mosaïque dans `nds_raven_hardware`. Il couvre les emplacements 0 à 3, les banques E, F et G, la palette standard quand les palettes étendues sont coupées, les correspondances 2D et 1D des objets bitmap, et la mosaïque horizontale et verticale des fonds et des objets.
- **Cœur NDS, décompressions par fonctions de rappel** (GBATEK, « BIOS Decompression Functions », « NDS/DSi Decompression Callbacks ») :
  - LZ77 (SWI 12h) et RL (15h), écrits par demi-mots, et Huffman (13h), écrit par mots ;
  - c'est du code ARM écrit pour RavenCore et placé dans ses BIOS. Il ne demande que l'ARMv4T, donc sert aux deux CPU. L'hôte laisse ces trois SWI au vecteur, et le CPU les exécute en mode superviseur ;
  - les fonctions du jeu (Open, Close, Get_8bit, Get_32bit), en ARM ou en Thumb, reçoivent l'adresse source courante ;
  - la SWI rend la taille décompressée, ou le code d'erreur négatif de Open ou de Close. Huffman recopie son arbre dans le tampon fourni par le jeu ;
  - comme le décrit GBATEK, l'écriture par demi-mots empêche LZ77 de relire l'octet qui vient d'être produit (déplacement 0).
- Test : décompressions par fonctions de rappel dans `nds_raven_machine`. Il couvre les trois SWI sur l'ARM9, avec une fonction Thumb, un Close et un Open qui rendent une erreur, et LZ77 sur l'ARM7.
- **Cœur NDS, homebrew de démonstration** (`cores/nds/homebrew/`), qui clôt l'étape 2 :
  - écrit en C et en assembleur pour RavenCore, sans libnds, avec une police de 5 × 7 points dessinée pour lui ;
  - compilé pour l'ARM9 (ARM946E-S) et l'ARM7 (ARM7TDMI) par Clang et ld.lld, puis réuni en ROM `.nds` par `nds_make_rom`. Cet outil écrit l'en-tête de GBATEK, sans logo ni zone sécurisée, et le fait valider par le cœur ;
  - à l'écran, du texte sur les deux moteurs, avec les couleurs de RavenEmu ;
  - il compte les images par VBlankIntrWait et les secondes par l'IRQ d'un minuteur ;
  - il reçoit la réponse de l'ARM7 par la FIFO de l'IPC, et affiche le pseudo du firmware et les touches appuyées ;
  - option `RAVENEMU_NDS_HOMEBREW`, activée dans la CI Linux, qui installe Clang et ld.lld et publie la ROM comme artefact `raven-hello-nds`. La ROM n'est jamais versionnée.
- Test : `nds_raven_homebrew` démarre la ROM, relit le texte des deux écrans dans la VRAM, puis vérifie les compteurs, la réponse de l'ARM7, le pseudo, les touches A et START, et les couleurs de l'image. `RAVENEMU_NDS_SCREENSHOT=chemin.ppm` enregistre les deux écrans.
- **Cœur NDS, bus de la cartouche** (GBATEK, « DS Cartridge I/O Ports », « DS Cartridge Protocol »), début de l'étape 3 :
  - registres AUXSPICNT, ROMCTRL et commande de 8 octets, mots reçus à 0x04100010 ;
  - accès réservé au CPU qui a le slot (EXMEMCNT bit 11), l'autre lit 0 ;
  - mode de lecture principal laissé par le démarrage direct. B7 lit les données : le flux reste dans son bloc de 4 Kio, les adresses bouclent au-delà de la puce, et 0 à 0x7FFF lisent 0x8000 + (adresse & 0x1FF). B8 rend l'identifiant de la puce. Les autres commandes rendent des 0 ;
  - temps de transfert tirés de ROMCTRL : horloge de 5 ou 8 cycles, commande, gap1, 4 octets par mot, gap2 tous les 0x200 octets. Chaque mot prêt lève le DRQ et déclenche la DMA « cartouche » du CPU qui a le slot. En fin de transfert, l'IRQ 19 part si AUXSPICNT la demande ;
  - le chiffrement KEY2 n'est pas modélisé : les données arrivent en clair, comme le DS les rend une fois déchiffrées.
- Homebrew : il lit un message placé à 0x8000 dans sa ROM, par la commande B7, la DMA « cartouche » et IntrWait sur l'IRQ de fin. `nds_make_rom` accepte un fichier de données à 0x8000 et écrit les ROMCTRL par défaut des puces MROM.
- Tests : `game_card_test` dans `nds_raven_hardware` (temps, boucle de 4 Kio, redirection, miroir, B8, transfert sans données, gap2, DRQ, IRQ), `card_owner_test` dans `nds_raven_machine` (EXMEMCNT bit 11), et le message lu par le homebrew dans `nds_raven_homebrew`.
- **Cœur NDS, sauvegardes de la cartouche** (GBATEK, « DS Cartridge Backup », « DS Firmware Serial Flash Memory ») :
  - puce sur le SPI de la cartouche : en mode SPI, chaque écriture d'AUXSPIDATA échange un octet ; AUXSPICNT bit 6 garde la puce sélectionnée ; le bus reste occupé (bit 7) 64 << débit cycles ;
  - EEPROM de 0,5 Kio (adresse d'un octet, 0Ah/0Bh pour 100h-1FFh), de 8 et 64 Kio (2 octets), de 128 Kio (3 octets) ; FRAM de 8 et 32 Kio ; Flash de 256 Kio, 512 Kio, 1 Mio et 8 Mio, avec leur identifiant JEDEC ;
  - commandes WREN, WRDI, RDSR, WRSR (protection WP et SRWD), RDID, lecture, écriture bouclée dans la page, et pour la Flash FAST, PW, PP, PE, SE, DP et RDP. Écritures sans délai, WEL remis à 0 en fin de commande ;
  - type choisi par l'hôte (`SaveType`) ou déduit de la taille d'un fichier de sauvegarde ; `dirty()` signale à l'hôte une écriture à enregistrer. La détection par les commandes du jeu reste à écrire.
- Homebrew : il compte ses démarrages dans une EEPROM de 8 Kio.
- Tests : `save_memory_test` et `card_spi_test` dans `nds_raven_hardware` ; dans `nds_raven_homebrew`, un premier démarrage compté, puis un second démarrage depuis le fichier de sauvegarde du premier.
- **Cœur NDS, détection du type de la puce de sauvegarde** (GBATEK, « DS Cartridge Backup », « Detection (in emulators) ») :
  - une cartouche neuve a une puce de type `automatic`. Le SDK envoie la commande et l'adresse depuis une fonction, les données depuis une autre : les octets écrits par l'instruction de la commande donnent la largeur d'adresse, dès le premier octet de données ;
  - 1 octet : EEPROM de 0,5 Kio ; 2 octets : EEPROM de 64 Kio (qui garde aussi les données des puces de 8 Kio et des FRAM) ; 3 octets : EEPROM de 128 Kio sur WR (02h), Flash de 1 Mio sur PW, PE, SE ou une lecture. Une Flash choisie par une lecture devient l'EEPROM de 128 Kio si la première écriture est WR ;
  - la commande en cours est rejouée sur la puce choisie ; un effacement se décide en fin de commande ; un fichier de sauvegarde garde la priorité (type d'après sa taille) ;
  - les bus donnent à la cartouche l'adresse de l'instruction qui écrit AUXSPIDATA (`InstructionHook`, `Cpu::instruction_address`).
- Homebrew : commande et adresse de l'EEPROM partent d'une fonction, les données d'une autre ; son type est reconnu seul. Ces deux fonctions sont en assembleur (`card_spi.s`), chacune avec une seule écriture d'AUXSPIDATA : en C, le Clang de la CI répartissait autrement ces écritures, et le test échouait sur `main`.
- Tests : `save_detection_test` dans `nds_raven_hardware` (largeurs de 1, 2 et 3 octets, instruction unique, bascule vers l'EEPROM de 128 Kio, Flash confirmée, effacement, fichier) ; `nds_raven_homebrew` démarre sans type imposé.
- **Cœur NDS, SPI de l'ARM7** (GBATEK, « DS Serial Peripheral Interface Bus (SPI) », « DS Power Management Device », « DS Touch Screen Controller (TSC) », « DS Firmware Header », « DS Firmware User Settings ») :
  - SPICNT et SPIDATA : choix de l'appareil, maintien du chip select (bit 11), occupation de 64 << débit cycles, IRQ 23 en fin de transfert (bit 14) ;
  - gestion de l'alimentation : registres 0 à 3, répétés jusqu'à 7Fh ; son et rétroéclairages allumés au démarrage ;
  - Flash du firmware (puce de 256 Kio du modèle de sauvegarde) au contenu généré par RavenCore : en-tête, calibrage Wi-Fi minimal avec une adresse MAC locale, réglages utilisateur en deux exemplaires avec compteur et CRC16 ;
  - écran tactile (TSC2046) : voies X, Y, Z1, Z2, températures, batterie et micro, sur 12 ou 8 bits, avec commande pendant la réponse ; le point touché suit le calibrage des réglages ; `Machine::set_touch` le règle, et EXTKEYIN bit 6 suit le crayon.
- **Cœur NDS, tables du son du BIOS de l'ARM7** (SWI 1Ah, 1Bh, 1Ch) : calculées par RavenCore d'après la description de GBATEK (sinus, hauteur, volume en pas de 0,1 dB), aux bornes de GBATEK ; la table des volumes reste une estimation à vérifier avec le son.
- Homebrew : l'ARM7 lit le point touché par le SPI, l'ARM9 le convertit en pixels avec le calibrage des réglages et le diviseur matériel.
- Tests : `spi_devices_test` dans `nds_raven_hardware` (alimentation, tactile, image du firmware, bus SPI, tables du son) ; dans `nds_raven_homebrew`, crayon levé, point (100, 50) touché, puis relevé.
- **Cœur NDS, horloge temps réel** (GBATEK, « DS Real-Time Clock (RTC) », Seiko S-35180) :
  - registre 0x04000138 de l'ARM7 : données, /SCK, CS et leurs directions ; commande puis paramètres, poids faible en tête, un bit par front montant ; la puce sort ses bits au front descendant. Une commande envoyée poids fort en tête est retournée ;
  - registres : état 1 (remise à zéro, mode 12 ou 24 h, drapeaux effacés à la lecture), état 2, date et heure en BCD, heure seule, alarmes, réglage, registre libre ;
  - la date avance avec le temps émulé, depuis celle réglée par l'hôte (`Machine::set_date_time`) ou par le jeu : l'émulation reste déterministe. Années 2000 à 2099, jour de la semaine compté à partir du lundi (0) et décalé par une écriture du jeu ;
  - les interruptions INT1 et INT2 suivent plus bas.
- Homebrew : l'ARM7 lit l'heure sur l'horloge, bit par bit, et l'ARM9 l'affiche.
- Tests : `nds_raven_rtc` (nouveau fichier) pilote l'horloge bit par bit : date et heure, temps qui passe, minuit, commande inversée, écriture d'un 29 février, mode 12 h et midi, registres, alarme 1, remise à zéro, commande invalide ; `nds_raven_homebrew` règle 21:30:45 et lit 21:30:46 une seconde plus tard.
- **Cœur NDS, son de l'ARM7** (GBATEK, « DS Sound »), registres 0x04000400 à 0x04000507 :
  - seize canaux (SOUNDxCNT, SAD, TMR, PNT, LEN). Tous lisent le PCM8, le PCM16 et l'IMA-ADPCM. Les canaux 8 à 13 jouent aussi une onde carrée à huit rapports, et les canaux 14 et 15 le bruit du registre à décalage de GBATEK ;
  - départs retardés de 1 échantillon (PSG), 3 (PCM) et 11 (ADPCM). Modes coup unique, boucle depuis PNT (l'état de l'ADPCM y est rechargé) et manuel, et drapeau Hold. Le bit 31 retombe au début du dernier échantillon ;
  - table des pas de l'ADPCM générée par la formule de GBATEK, avec ses trois corrections ;
  - mixeur aux largeurs de GBATEK (volume, diviseur, panoramique, maître) :
    - chaque sortie, gauche et droite, vient du mixeur ou des canaux 1 et 3 ;
    - le biais s'ajoute, puis le signal est borné à 0..3FFh ;
    - un échantillon stéréo sort toutes les 1024 périodes de l'horloge système, soit environ 32 728 Hz, et l'hôte le lit dans `Machine::audio` ;
  - SWI 08h de l'ARM7, `SoundBias`. Le démarrage direct met le biais à 200h, comme le firmware, car les jeux jouent sans le régler ;
  - pas encore : la sortie vers Libretro.
- Tests : `nds_raven_sound` (nouveau fichier) joue sur une mémoire de test :
  - le PSG et ses rapports, le bruit ;
  - le PCM8 en coup unique et avec Hold, le PCM16 en boucle ;
  - le décodage ADPCM, vérifié par un calcul indépendant de la formule de GBATEK, et l'ADPCM en boucle ;
  - le mixeur, le routage des canaux 1 et 3, le maître coupé et le biais.

  `nds_raven_machine` vérifie le biais au démarrage direct.
- **Cœur NDS, capture du son** (GBATEK, « DS Sound Capture ») :
  - deux captures (SNDCAPxCNT, DAD et LEN), en PCM16 ou PCM8, en boucle ou en coup unique. La capture 0 suit le minuteur du canal 1, la 1 celui du canal 3 ;
  - sources : le mixeur gauche ou droit, borné à ±8000h, ou le canal 0 ou 2 après son volume, avec les deux bogues de GBATEK : -8000h quand les deux canaux sont négatifs, et débordement sur 16 bits de l'addition ;
  - addition des canaux 0 + 1 et 2 + 3 : le canal 1 ou 3 s'ajoute à l'autre avant le panoramique et ne sort plus seul. SOUNDCNT peut l'exclure du mixeur, pas de la capture ;
  - arrondi de GBATEK : vers zéro quand le bit fort de la partie fractionnaire est levé ;
  - les échantillons sont écrits en mémoire dès leur capture : le FIFO n'est pas modélisé.
- **Cœur NDS, rampe de `SoundBias`** : le biais monte ou descend d'un pas toutes les r1 boucles d'attente du BIOS (4 cycles chacune, d'après la table de `WaitByLoop` de GBATEK), et l'ARM7 reste dans le BIOS jusqu'à la fin de la rampe. Le coût propre d'un pas, que GBATEK ne donne pas, n'est pas compté.
- Son : un canal arrêté par le jeu se tait désormais, sauf avec Hold. Il gardait jusqu'ici son dernier échantillon.
- Tests :
  - `nds_raven_sound` : canal arrêté, arrondi, capture des mixeurs en PCM16 et PCM8, minuteurs des deux captures, capture du canal 0, ses deux bogues, addition, rampe du biais ;
  - `nds_raven_machine` : un programme de l'ARM7 appelle `SoundBias` ; l'ARM7 reste dans le BIOS pendant toute la rampe.
- **Cœur NDS, affichage depuis la RAM principale** (GBATEK, « DS Video Capture and Main Memory Display Mode ») :
  - en mode 3 de DISPCNT, le moteur A montre l'image de 256 × 192 points envoyée à DISP_MMEM_FIFO (0x04000068), deux points par mot, le bit 15 ignoré ; la luminosité maîtresse s'y applique ;
  - la DMA de l'ARM9 en mode 4 alimente la FIFO par rafales, de 4 mots selon GBATEK. Un canal activé attend la ligne 0 de l'image suivante ;
  - RavenCore remplit la FIFO au début de chaque ligne visible, puis en retire la ligne. La profondeur réelle du FIFO n'est pas donnée par GBATEK : la file garde ici deux lignes, et un point qui manque s'affiche noir ;
  - pas encore : la capture d'écran (DISPCAPCNT), qui lit aussi cette FIFO, et le départ de DMA « début d'affichage ».
- Test : `nds_raven_machine` affiche une image de la RAM principale par la DMA 3, et vérifie l'attente de la ligne 0, après une activation comme après une relance en cours d'image, ainsi que les écritures du CPU dans la FIFO.
- **Cœur NDS, interruptions de l'horloge** (GBATEK, « DS Real-Time Clock (RTC) », « DS Serial Port », « SIO General-Purpose Mode ») :
  - INT1 selon l'état 2 : fréquences de 1 à 16 Hz, chaque minute en front, chaque minute basse 30 s ou 7,9 ms, alarme 1. INT2 : alarme 2 ;
  - alarmes : jour de la semaine, heure et minute, chacun comparé si son bit 7 est levé, au début de chaque minute ;
  - drapeaux de l'état 1 (bits 4 et 5), effacés à la lecture ;
  - la broche /INT est reliée à SI. RCNT (0x04000134) la relit au bit 2, et un front descendant lève l'IRQ 7 de l'ARM7 en mode général, SI en entrée et son interruption permise. L'ordonnanceur prévoit le prochain changement de la broche ;
  - choix de RavenCore, faute de détail dans GBATEK : une onde de fréquence est basse pendant la première moitié de sa période. La minute de 30 s est basse aux secondes 0 à 29. Une interruption en front ou d'alarme reste basse jusqu'à la lecture de l'état 1. INT1 et INT2 partagent la broche ;
  - pas modélisée : la sortie à 32 kHz (INT1 1xxxb).
- Tests :
  - `nds_raven_rtc` : chaque mode d'INT1, l'alarme 2, les drapeaux, et RCNT avec l'IRQ 7 sur un front seulement ;
  - `nds_raven_machine` : RCNT et l'état 2 réglés par le bus de l'ARM7, puis l'IRQ 7 levée au début de la minute, y compris après un changement d'heure par l'hôte.
- **Cœur NDS, 3D : moteur de géométrie** (GBATEK, « DS 3D Overview », « DS 3D I/O Map », « DS 3D Geometry Commands », « DS 3D Matrix Load/Multiply », « DS 3D Matrix Stack », « DS 3D Status », « DS 3D Tests ») :
  - commandes reçues par GXFIFO (0x04000400), groupées ou non, ou par leurs ports (0x04000440 à 0x040005FF). Le FIFO a 256 entrées et le PIPE 4, avec la règle de passage de l'un à l'autre décrite par GBATEK. Les commandes invalides sont ignorées ;
  - chaque commande attend tous ses paramètres, puis dure le temps de la table de GBATEK. MTX_MULT et MTX_TRANS prennent 30 cycles de plus en mode 2. SWAP_BUFFERS arrête le moteur jusqu'au V-Blank, plus 392 cycles. Un CPU qui écrit dans le FIFO plein attend qu'une place se libère ;
  - matrices de 32 bits, dont 12 après la virgule (`ppu/geometry/matrix.hpp`) : chargements 4 × 4 et 4 × 3, identité, produits 4 × 4, 4 × 3 et 3 × 3, échelle et translation, en C = M × C ;
  - quatre modes de matrice, et les piles de projection, de coordonnées, de directions et de texture, avec leurs erreurs (`ppu/geometry/matrix_unit.cpp`) ;
  - GXSTAT : tests, piles, FIFO, moteur occupé, et l'IRQ 21 du FIFO, tenue tant que sa condition est vraie. Le registre relit aussi CLIPMTX_RESULT et VECMTX_RESULT ; POS_TEST et VEC_TEST rendent leurs résultats ;
  - DMA de géométrie (mode 7) : jusqu'à 112 mots à la fois, chaque fois que le FIFO passe sous la moitié ;
  - pas encore : BOX_TEST répond « dedans ». Le rendu viendra ensuite.
- `run_dma` peut s'arrêter après un nombre d'unités, le canal restant actif jusqu'à la dernière.
- Tests :
  - `nds_raven_geometry` (nouveau fichier) : produits et arrondis, ordre C = M × C, modes, chargements 4 × 3, piles et leurs erreurs, commandes groupées et invalides, PIPE et FIFO, durées, IRQ, SWAP_BUFFERS, POS_TEST, VEC_TEST et son débordement ;
  - `nds_raven_machine` : IRQ 21 tenue malgré l'acquittement, CPU arrêté devant le FIFO plein, SWAP_BUFFERS libéré au V-Blank, DMA de géométrie par blocs de 112 mots.
- **Cœur NDS, 3D : sommets et polygones** (GBATEK, « DS 3D Polygon Attributes », « DS 3D Polygon Definitions by Vertices », « DS 3D Texture Attributes », « DS 3D Texture Coordinates », « DS 3D Display Control », « DS 3D Status ») :
  - sommets : COLOR (5 bits étendus à 6), TEXCOORD, VTX_16, VTX_10, VTX_XY, VTX_XZ, VTX_YZ et VTX_DIFF. POS_TEST remplace le dernier sommet ;
  - coordonnées de texture : modes 0, 1 (au TEXCOORD) et 3 (au VTX), sur 16 bits. Le mode 2 vient avec l'éclairage ;
  - BEGIN_VTXS et POLYGON_ATTR, TEXIMAGE_PARAM, PLTT_BASE. Triangles et quadrilatères séparés ou en bandes : une bande de triangles sur deux est retournée, et les quadrilatères en bande se lisent v0, v1, v3, v2 ;
  - découpage contre les six faces du volume de vue (`ppu/geometry/clipper.cpp`), attributs interpolés. Un polygone qui coupe le plan lointain est caché sans POLYGON_ATTR bit 12 ;
  - faces avant et arrière d'après l'aire à l'écran, cachées par les bits 6 et 7 ; les segments sont toujours gardés. Polygones d'un point au-delà de DISP_1DOT_DEPTH ;
  - viewport, (0, 0) en bas à gauche ;
  - RAM des polygones et des sommets (`ppu/geometry/polygon_ram.hpp`) : 2048 polygones, 6144 sommets, sommets partagés dans les bandes sans découpage. Le jeu est échangé au SWAP_BUFFERS, avec ses deux bits. RAM_COUNT, et DISP3DCNT bit 13 en cas de débordement ;
  - choix de RavenCore, faute de détail dans GBATEK : l'ordre des faces et l'arrondi du découpage, le test de face, et les polygones cachés par leur face laissés hors de la RAM.
- Tests :
  - `nds_raven_polygons` (nouveau fichier) : triangles, formats des sommets, faces, segments, bandes et partage des sommets, découpage sur chaque bord, plans lointain et proche, viewport, polygones d'un point, coordonnées de texture, échange, RAM pleine ;
  - `nds_raven_machine` : débordement par le bus de l'ARM9, relu puis acquitté dans DISP3DCNT.
- **Cœur NDS, 3D : éclairage** (GBATEK, « DS 3D Polygon Light Parameters ») :
  - DIF_AMB (le bit 15 fait de la couleur diffuse celle du sommet), SPE_EMI, LIGHT_VECTOR, LIGHT_COLOR et SHININESS ;
  - NORMAL calcule la couleur du sommet selon le pseudo-code de GBATEK : émission, puis, pour chaque lumière active (POLYGON_ATTR bits 0-3), le spéculaire, le diffus et l'ambiant. Le diffus vaut max(0, -L · N), et la brillance max(0, -H · N)², ou la table de brillance ;
  - le vecteur de la lumière et la normale passent par la matrice des directions. H = (L + (0, 0, -1)) / 2, car la ligne de visée ne tourne jamais ;
  - coordonnées de texture en mode 2, calculées depuis la normale ;
  - NORMAL dure 9 cycles, plus un par lumière active au-delà de la première ;
  - précision, faute de détail dans GBATEK : les composantes de 0 à 31 valent 0 à 1,0, les niveaux gardent 12 bits de fraction, la somme est arrondie au plus proche et bornée à 31.
- Test : `nds_raven_lighting` (nouveau fichier) couvre :
  - l'émission, l'ambiant, la somme bornée et la couleur par DIF_AMB ;
  - le diffus plein, à moitié et de dos, et deux lumières de couleurs différentes ;
  - les rotations par la matrice des directions, et le vecteur H ;
  - la brillance, sans table et avec ;
  - la durée de NORMAL selon les lumières, et la texture en mode 0 et 2.
- **Cœur NDS, 3D : rendu** (`ppu/raster/`, d'après GBATEK, « DS 3D Rear-Plane », « DS 3D Polygon Attributes », « DS 3D Toon, Edge, Fog, Alpha-Blending, Anti-Aliasing », « DS 3D Final 2D Output ») :
  - registres du rendu, de 0x04000320 à 0x040003BF, en écriture seule. RDLINES_COUNT se lit 46 : le tampon de lignes n'est jamais à court ;
  - image de 256 × 192 points, refaite à la ligne 214 de chaque image depuis la RAM de rendu. Elle part du plan arrière : CLEAR_COLOR (couleur, alpha, identifiant) et CLEAR_DEPTH, étendu de 15 à 24 bits ;
  - polygones opaques et en fil de fer (les bords seuls), puis translucides, dans l'ordre de la RAM ;
  - profondeur en Z, (z / w + 1) × 800000h, ou en W (SWAP_BUFFERS bit 1). Le test garde le plus proche, ou l'égal à ±200h près (POLYGON_ATTR bit 14). Un translucide n'écrit sa profondeur qu'avec le bit 11 ;
  - test alpha (DISP3DCNT bit 2, ALPHA_TEST_REF) et mélange des translucides (bit 3), en (P × (A + 1) + F × (31 - A)) / 32 ;
  - couleurs des sommets et coordonnées de texture interpolées en perspective, par 1 / w. Le calcul se fait en entiers seulement : le rendu reste déterministe pour les états instantanés et RetroAchievements ;
  - calque 3D en BG0 du moteur A, avec DISPCNT bit 3 ou en mode 6, défilé par BG0HOFS sur 512 points ;
  - choix de RavenCore, faute de règle dans GBATEK : un point est couvert si son centre est dans le polygone, bords gauche et haut compris. Deux polygones qui partagent une arête ne laissent ni trou ni doublon. Un polygone qui ne couvre aucun centre en couvre un, à son premier sommet. Un polygone d'aire nulle se trace comme une ligne ;
  - pas encore : textures, plan arrière en bitmap, tri automatique des translucides, polygones d'ombre, contours, brouillard, anticrénelage, ombrage toon, mélange de la 3D avec la 2D, capture d'écran.
- En local, Pokémon Perle affiche sa scène 3D en BG0, en blanc faute de textures. Quelques trous d'un point restent entre des polygones voisins qui ne partagent pas leurs sommets : la géométrie y laisse un vrai jour de moins d'un point, que la règle du centre ne couvre pas.
- Tests :
  - `nds_raven_render` (nouveau fichier) couvre :
    - le plan arrière, et la couverture d'un rectangle, d'une arête partagée et d'un quadrilatère coupé en deux ;
    - les tests de profondeur, la translucidité et le bit 11 ;
    - le fil de fer, le test alpha, les segments et les polygones d'un point ou sans centre couvert ;
    - l'interpolation linéaire et en perspective, avec des w de plus de 20 bits, et les profondeurs en Z et en W ;
    - la ligne en BGR555 ;
  - `nds_raven_machine` : un triangle envoyé par le bus de l'ARM9 sort rouge à l'écran du bas. Le test vérifie aussi le défilé par BG0HOFS, le mode 6, le mode 0 sans le bit 3 et RDLINES_COUNT.
- **Cœur NDS, 3D : textures** (`ppu/raster/texture_sampler.cpp`, `texture_blend.hpp`, d'après GBATEK, « DS Memory Control - VRAM », « DS 3D Texture Attributes », « DS 3D Texture Formats », « DS 3D Texture Blending ») :
  - VRAM : les banques A à D deviennent les emplacements de texture 0 à 3 (MST 3), E les emplacements de palette 0 à 3, F et G l'emplacement 0, 1, 4 ou 5. Le CPU ne les voit plus ;
  - TEXIMAGE_PARAM : adresse, taille de 8 à 1024 texels par côté, bornage ou répétition, retournement, couleur 0 transparente. PLTT_BASE, par pas de 16 octets (8 pour 4 couleurs) ;
  - les sept formats : A3I5 (alpha étendu en A × 4 + A / 2), 4, 16 et 256 couleurs, compressé 4 × 4 et ses quatre modes, A5I3 et couleur directe ;
  - mélange avec la couleur du sommet selon le mode du polygone : modulation, décalque, toon et surbrillance par TOON_TABLE (DISP3DCNT bit 1) ;
  - DISP3DCNT bit 0 coupe les textures ;
  - l'alpha devient propre à chaque point. Un point d'alpha 0 n'est pas dessiné, le test alpha porte sur l'alpha final, et un point translucide se mêle au tampon sans écrire sa profondeur (sauf POLYGON_ATTR bit 11). Les polygones à texture A3I5 ou A5I3 sont tracés avec les translucides ;
  - choix de RavenCore, faute de détail dans GBATEK :
    - l'adresse d'un texel boucle sur les 512 Kio des textures ;
    - les couleurs mêlées du format compressé se calculent sur 5 bits par composante ;
    - Rv indexe la table toon par ses 5 bits hauts ;
    - sans texture, le décalque rend la couleur du sommet, et le toon utilise un texel blanc.
- En local, Pokémon Perle affiche maintenant sa scène texturée : arbres, clôtures, fleurs, chemins et personnage. Elle tourne à environ 88 images par seconde en Release sur la machine de test.
- Tests :
  - `nds_raven_texture` (nouveau fichier) couvre :
    - les emplacements de VRAM ;
    - les sept formats et les quatre modes du format compressé, dans les emplacements 0 et 2 ;
    - bornage, répétition et retournement dans les deux directions ;
    - les formules de mélange ;
    - le rendu d'un carré texturé : transparence, décalque, toon, surbrillance, translucides A3I5 et A5I3, test alpha et profondeur par point ;
  - `nds_raven_machine` : un triangle texturé par le bus de l'ARM9, VRAMCNT et TEXIMAGE_PARAM compris.
- **Cœur NDS, 3D : ombres, plan arrière en bitmap, tri des translucides** (d'après GBATEK, « DS 3D Shadow Polygons », « DS 3D Rear-Plane », « SWAP_BUFFERS ») :
  - polygones d'ombre (mode 3) :
    - ceux d'identifiant 0, le masque, marquent un tampon de pochoir là où ils passent le test de profondeur, sans rien dessiner ;
    - les autres, le rendu, se dessinent seulement là où le pochoir est vide et sur un point d'un autre identifiant ; ils vident le pochoir qu'ils lisent ;
    - deux ombres superposées de même identifiant ombrent donc une fois, et deux d'identifiants différents deux fois ;
  - plan arrière en bitmap (DISP3DCNT bit 14) : couleur et alpha sur 1 bit dans l'emplacement de texture 2, profondeur dans le 3. Le bitmap de 256 × 256 points est décalé par CLRIMAGE_OFFSET et répété ; l'identifiant reste celui de CLEAR_COLOR ;
  - tri automatique des translucides, sauf avec SWAP_BUFFERS bit 0 ;
  - choix de RavenCore, faute de détail dans GBATEK :
    - le tri se fait par ligne du haut, puis par ligne du bas, et l'ordre de la RAM départage ;
    - CLRIMAGE_OFFSET prend Y en bits 8 à 15, pour couvrir 0 à 255 ;
    - le rendu d'une ombre vide le pochoir de chaque point qu'il couvre, avant le test de profondeur, et prend la couleur du mode modulation ;
    - les points opaques et ceux des ombres écrivent leur identifiant ; les autres points translucides non (voir les contours plus bas).
- En local, Pokémon Perle n'utilise jusqu'à l'image 3000 ni ombres ni plan arrière en bitmap, mais trie ses translucides. Son image reste identique à celle de la tranche précédente.
- Tests :
  - `nds_raven_shadow` (nouveau fichier) : sol dans le volume, devant et derrière, masque sans dessin, identifiants, pochoir vidé par le rendu et à chaque image ;
  - `nds_raven_render` : plan arrière en bitmap, décalage, profondeur sur 15 bits, tri par lignes, égalités et stabilité sur 40 polygones.
- **Cœur NDS, 3D : contours, brouillard, taille des polygones** (d'après GBATEK, « EDGE_COLOR », « FOG_COLOR », « FOG_OFFSET », « FOG_TABLE », « Polygon Size ») :
  - marquage des contours (DISP3DCNT bit 5, `ppu/raster/edge_marking.cpp`), une fois tous les polygones tracés :
    - un point marqué comme bord d'un polygone opaque prend la couleur EDGE_COLOR[identifiant / 8] ;
    - il faut pour cela que l'un de ses quatre voisins ait un autre identifiant et une profondeur strictement plus grande ;
    - hors de l'écran, le voisin est le plan arrière ;
  - brouillard (DISP3DCNT bits 6 à 11, `ppu/raster/fog.cpp`) :
    - 32 bornes à partir de FOG_OFFSET, densités de FOG_TABLE interpolées entre deux bornes, et 127 qui vaut 128 ;
    - mélange de la couleur et de l'alpha, ou de l'alpha seul ;
    - alpha du brouillard forcé à 31 avant la première borne (le « Fog Glitch ») ;
    - le drapeau de brouillard vient du plan arrière (CLEAR_COLOR bit 15, ou bit 15 du bitmap de profondeur). Un point opaque le remplace par POLYGON_ATTR bit 15, un point translucide le combine en ET ;
  - taille des polygones :
    - pleine taille, bords bas et droit compris, pour les fils de fer, les opaques avec contours ou anticrénelage, et les translucides avec mélange ;
    - petite taille sinon ;
    - en pleine taille, une ligne couvre tous les points que touche l'intervalle entre ses bords. Le bord droit vertical reste exclu ;
  - choix de RavenCore, faute de détail dans GBATEK :
    - hors de l'écran, le voisin a la profondeur de CLEAR_DEPTH ;
    - le brouillard compare la profondeur aux bornes sur 15 bits (profondeur / 200h) et s'applique après les contours ;
    - les points translucides, hors ombres, n'écrivent plus leur identifiant : GBATEK ne cite que leur profondeur comme gêne pour les contours ;
  - pas encore :
    - l'anticrénelage, car GBATEK ne donne pas la couverture des bords ;
    - le mélange de la 3D avec la 2D.
- En local, Pokémon Perle utilise les contours.
  - Ses polygones passent en pleine taille, et les trous d'un point entre ses quads voisins disparaissent : les 49 152 points de l'écran 3D sont couverts.
  - Les personnages reçoivent le contour gris foncé du jeu.
  - Question ouverte : le décor (identifiant 0) touche le bord de l'écran, et le plan arrière a l'identifiant 63. La règle de GBATEK, qu'il donne lui-même comme incertaine, trace donc un liseré noir d'un point tout autour de l'image 3D. Cela reste à confirmer sur une vraie console.
- Tests :
  - `nds_raven_edge_marking` (nouveau fichier) :
    - couleurs, identifiants et profondeurs des voisins ;
    - bord de l'écran, plan arrière en bitmap ;
    - drapeaux de bord et identifiants sous un translucide ;
    - taille des polygones, bords gauche et droit obliques et bord droit vertical ;
  - `nds_raven_fog` (nouveau fichier) : densités et bornes, mélange, alpha seul, « Fog Glitch », drapeaux du plan arrière, des opaques et des translucides, ordre après les contours ;
  - la scène de rendu commune des tests, `tests/render_scene.hpp`.
- **Cœur NDS : mélange de la 3D avec la 2D, capture d'écran** (d'après GBATEK, « DS 3D Final 2D Output », « DISPCAPCNT », « DS Video Display System Block Diagram ») :
  - calque 3D en première cible de la transparence (BLDCNT mode 1, BG0 première cible, seconde cible dessous) :
    - chaque point prend EVA = alpha / 2 et EVB = 16 - alpha / 2 au lieu de BLDALPHA ;
    - GBATEK donne cette formule avec un « probably (?) », et la règle des fenêtres qu'il cite comme incertaine n'est pas reprise ;
    - éclaircissement et assombrissement restent ceux de la 2D ;
  - capture d'écran du moteur A (`ppu/display_capture.cpp`), DISPCAPCNT en 0x04000064 :
    - source A : l'image composée (fonds, 3D, objets, effets, avant la luminosité maîtresse) ou la 3D seule ;
    - source B : la VRAM affichée (décalage de lecture ignoré en mode d'affichage VRAM) ou la FIFO de la RAM principale ;
    - A, B, ou leur mélange (A × alphaA × EVA + B × alphaB × EVB) / 16 ;
    - quatre tailles, décalages repliés sur 128 Kio, écriture dans une banque A à D donnée au LCDC ;
    - le bit 31 lance la capture à la ligne 0 suivante et retombe à la ligne 192 ;
  - le moteur A compose ses calques dans tous les modes d'affichage, car la capture lit son image, par exemple pendant l'affichage de la VRAM ;
  - choix de RavenCore, faute de détail dans GBATEK :
    - l'image composée et la FIFO ont l'alpha 1, et la 3D l'alpha 1 sur ses points non vides ;
    - le mélange est borné à 31, et EVA comme EVB à 16 ;
    - une capture de 128 points de large écrit des lignes de 128 points, en lisant la VRAM par lignes de 256 ;
    - remettre le bit 31 à 0 arrête la capture en cours.
- En local, Pokémon Perle n'utilise jusqu'à l'image 3000 ni la capture ni le mélange du calque 3D. Son image reste identique au point près.
- Tests :
  - `nds_raven_display_capture` (nouveau fichier) couvre :
    - les sources, le mélange et ses bornes, les alphas ;
    - les tailles et les décalages, et la banque hors du LCDC ;
    - le début et la fin de la capture, et la lecture de la FIFO ;
  - `nds_raven_hardware` : alpha 3D contre BLDALPHA, calque du dessus, assombrissement, image composée en mode VRAM ;
  - `nds_raven_machine` :
    - capture par le bus de l'ARM9 pendant l'affichage de la VRAM, et bit 31 qui retombe ;
    - capture de la FIFO.
- **Cœur NDS : boutons, couvercle, IRQ du clavier** (`input/keypad.hpp`, d'après GBATEK, « GBA Keypad Input », « DS Keypad », « EXTKEYIN ») :
  - `Machine::set_button` appuie ou relâche A, B, Select, Start, la croix, R, L (KEYINPUT, lu par les deux CPU), X, Y et Debug (EXTKEYIN de l'ARM7) ;
  - KEYCNT de chaque CPU : l'IRQ 12 vient quand un des boutons choisis est appuyé (OU) ou tous (ET), si le bit 14 le permet ;
  - `Machine::set_lid_closed` pose EXTKEYIN bit 7. L'ouverture demande l'IRQ 22 de l'ARM7 (« Screens unfolding ») ;
  - choix de RavenCore, faute de détail dans GBATEK :
    - la condition de KEYCNT est vérifiée quand KEYINPUT change, et quand un CPU écrit son KEYCNT, pour ce CPU seulement. Cela fait une IRQ par changement, pas une IRQ continue tant qu'un bouton reste appuyé ;
    - en ET, aucun bouton choisi ne demande rien ;
    - X, Y et Debug ne comptent pas pour KEYCNT ;
  - le stylo et l'écran tactile existaient déjà (`Machine::set_touch`, SPI et EXTKEYIN bit 6).
- En local, Pokémon Perle réagit aux boutons : après A puis Start à l'écran-titre, l'introduction d'une nouvelle partie commence (« Mon nom est Sorbier. »).
- Test : `nds_raven_machine` lit, par les bus des deux CPU :
  - chaque bouton de KEYINPUT et d'EXTKEYIN ;
  - KEYCNT (OU, ET, sans bouton choisi, bit 14, état répété, bouton hors KEYINPUT, écriture par chaque CPU) ;
  - le couvercle et son IRQ.
- **Cœur NDS : états instantanés de toute la machine** (`Machine::save_state`, `Machine::load_state`, `state/state_archive.hpp`) :
  - l'en-tête est commun aux cœurs RavenCore : « RVNS », la version 1 du format NDS, la console 3 (DS) et l'empreinte SHA-256 de la ROM. L'empreinte est calculée au premier état, puis gardée ;
  - l'état comprend :
    - les deux CPU, CP15 et ses TCM ;
    - les mémoires, la VRAM et ses banques ;
    - les deux moteurs 2D, la géométrie (FIFO, matrices, éclairage, RAM des polygones des deux jeux) et l'image 3D en cours ;
    - la capture, le son et sa capture ;
    - la DMA, les timers, l'IPC, le diviseur et la racine ;
    - la cartouche et sa sauvegarde, le SPI (alimentation, firmware, écran tactile) et l'horloge ;
    - les boutons, l'ordonnanceur et l'image affichée ;
  - chaque composant décrit son état par une seule fonction `serialize`, qui sert à l'écriture comme à la lecture : l'ordre des champs ne peut pas différer entre les deux ;
  - à la lecture, les valeurs qui servent d'indices sont vérifiées : têtes et tailles des files, ligne et phase de l'écran, région mémoire des bus, type et taille de la sauvegarde, sommets des polygones, index ADPCM, bit de l'horloge, point touché. Un état faux, tronqué, d'une autre version, d'une autre console ou d'une autre ROM lève `SaveStateError` ;
  - un état refusé laisse la machine à moitié restaurée. L'hôte charge donc toujours dans une machine neuve, comme le fait déjà le cœur GBA ;
  - le son produit et pas encore retiré ne fait pas partie de l'état. Le chargement le vide ;
  - le CPU ARM commun (`cores/common/arm`) gagne lui aussi sa fonction `serialize` (registres, banques, SPSR, position dans le flot). Le cœur GBA, qui a son propre CPU, ne change pas ;
  - le cœur NDS se lie à `ravenemu_common`, pour les lectures et écritures binaires et SHA-256.
- En local, sur Pokémon Perle (64 Mio) :
  - un état pèse 7,3 Mo, dont 4 Mio de RAM principale. Il se sauve en 2,4 ms et se recharge en 1,5 ms, une fois l'empreinte de la ROM calculée ;
  - rechargé dans une machine neuve à 8 moments du jeu, il donne 120 images identiques, le même son et le même état final. Une fois, sur 600 images avec un appui sur A, aucune image ne diffère ;
  - sauvé puis rechargé 109 fois en 4 000 images, à des instants décalés dans l'image, il n'est jamais refusé, et la machine finit identique à une machine témoin.
- Tests :
  - `nds_raven_state` (nouveau fichier) couvre :
    - l'aller-retour de chaque type et le format gros-boutiste ;
    - le refus d'un vecteur de mauvaise taille, d'une file trop longue, d'un polygone qui désigne un sommet absent ou qui a plus de 10 sommets ;
    - chaque valeur vérifiée, en modifiant l'octet du champ ;
    - le son vidé au chargement ;
  - `nds_raven_machine` : une machine active (deux CPU, timer, son, 3D, bouton, crayon), sauvée au milieu d'une ligne et rechargée dans une machine neuve, continue à l'identique (images, son, état). Les en-têtes faux, l'autre ROM, l'état tronqué ou trop long sont refusés.
- **RavenNDS, le cœur Libretro du Nintendo DS** (`libretro/src/nds/nds_libretro.cpp`, bibliothèque `ravenemu_nds_libretro`, fichier d'information « Nintendo - Nintendo DS (RavenNDS) »). C'est un adaptateur à part, sur la machine DS : celui de RavenGBC et RavenGBA ne change pas. Il démarre les ROM `.nds` directement, sans BIOS ni firmware de Nintendo ; une ROM dont la zone sécurisée est chiffrée est refusée, avec la raison à l'écran.
  - **Image** : les deux écrans l'un sous l'autre, 256 × 384 en XRGB8888, à 59,83 images par seconde.
  - **Son** : stéréo à 32 728,5 Hz. Le son d'une image que le frontend ne veut pas (avance rapide, run-ahead) est retiré sans être livré.
  - **Manette** : la croix, A, B, X, Y, L, R, Start et Select. Deux directions opposées ne s'appuient pas ensemble, comme sur la console.
  - **Écran tactile** : le pointeur du frontend (l'écran du téléphone ou la souris), sur l'écran du bas. Un appui sur l'écran du haut ne pose pas le crayon.
  - **Horloge** : la date et l'heure de l'appareil au chargement du jeu, puis le temps émulé.
  - **Sauvegarde** : SAVE_RAM a une taille fixe de 1 Mio, celle de la plus grande puce que la détection choisit, car le type d'une puce ne se connaît qu'une fois le jeu lancé. La puce en occupe le début, le reste vaut 0xFF. Une sauvegarde brute de cartouche, plus courte, que RetroArch recopie au début de SAVE_RAM, est reprise par la puce quand la détection choisit son type (`SaveMemory::set_backing`). Un redémarrage garde ce que le jeu a écrit.
  - **États instantanés** : « RVL1 », la longueur, puis l'état de la machine, dans une taille fixe (un état neuf, plus la puce, plus 1 Mio de marge pour la 3D). L'état est lu dans une machine neuve, qui ne remplace l'ancienne qu'une fois l'état accepté ; la puce de l'état devient alors la sauvegarde. La machine neuve reprend l'empreinte de la ROM de l'ancienne (`Machine::reuse_rom_hash`, ROM comparée octet par octet) au lieu de recalculer son SHA-256.
  - Pas encore de carte mémoire pour RetroAchievements, d'options (langue, disposition des écrans), de micro, de codes de triche ni de couvercle.
  - **Pas encore dans les archives publiées** : `libretro/package.sh` prend désormais la liste des cœurs, RavenGBC et RavenGBA par défaut. La CI construit et teste RavenNDS sur toutes les plateformes, et le range à part, en aperçu (`ravenemu-nds-preview-*`), pour l'essayer dans RetroArch.
- **Écran tactile** : au point 255, X valait 1000h, plus que les 12 bits du convertisseur, et le bit de tête, qui doit rester nul, passait à 1. X s'arrête désormais à FFFh (choix de RavenCore).
- En local, Pokémon Perle passe par l'interface Libretro de RavenNDS :
  - chargement en 0,28 s ;
  - 7,8 ms par image sur la machine de développement, deux fois plus vite que le temps réel, avec 547 paires d'échantillons par image ;
  - après A puis Start, l'introduction d'une nouvelle partie s'affiche, avec le professeur Sorbier ;
  - un état de 7,3 Mo se sauve en 24 ms et se relit en 53 ms (273 ms sans reprendre l'empreinte). Rejouées après l'état, 300 images avec des appuis sur A donnent les mêmes images et le même son ;
  - l'horloge prend la date et l'heure de l'appareil.
- Tests :
  - `libretro_smoke_nds` passe uniquement par l'interface Libretro, sur une ROM écrite pour le test. Les programmes de l'ARM9 et de l'ARM7 sont assemblés par llvm-mc, avec la source en commentaire. Il vérifie :
    - le nom, la version, l'extension, la géométrie, la fréquence des images et celle du son ;
    - le refus d'une ROM absente, trop courte ou au CRC faux ;
    - l'image des deux écrans et le son, livré ou non selon le frontend ;
    - les douze boutons, les directions opposées et le crayon, avec ses coordonnées lues par l'ARM7 sur l'écran tactile ;
    - la sauvegarde brute reprise par la puce détectée, le compte du jeu écrit dans SAVE_RAM, et seule SAVE_RAM exposée ;
    - les états : même image et même son après relecture, refus d'un en-tête, d'une longueur ou d'un état faux, et d'un tampon trop petit. La sauvegarde suit la puce de l'état, et un état d'avant la détection reprend la sauvegarde du moment. Le redémarrage et le retrait du jeu sont aussi couverts ;
  - `nds_raven_save_memory` (tests de la puce, sortis de `nds_raven_hardware` sans changement) couvre en plus le contenu de l'hôte : coupé, complété par des 0xFF, lu dès la détection, repris quand la Flash devient une EEPROM de 128 Kio, ignoré quand le type est imposé ;
  - `nds_raven_hardware` : X au plus FFFh ;
  - `nds_raven_machine` : l'empreinte reprise d'une machine sur la même ROM, jamais d'une autre.
- **Sonde de temps du cœur NDS** (`cores/nds/homebrew/timing_arm9.c`, `timing_arm7.c`), un homebrew écrit pour RavenCore et compilé par la CI en `raven_timing.nds` (artefact `raven-timing-nds`). Elle mesure 16 fois chacun, en cycles de 33 MHz sur le seul minuteur de l'ARM9 :
  - les allers-retours ARM9 → ARM7 → ARM9 par IPCSYNC, par la RAM principale et par la FIFO de l'IPC ;
  - le retard du drapeau IF sur le débordement d'un minuteur ;
  - une copie DMA immédiate de 256 mots.

  Le résultat s'affiche à l'écran. Lancée sur une vraie console, la même ROM donne la référence matérielle.
- Test : `nds_raven_timing` lance la sonde dans le cœur et relit les durées. Il vérifie les bornes du modèle actuel :
  - un aller-retour reste sous une tranche plus les boucles d'attente ;
  - le drapeau du minuteur se voit à date fixe ;
  - la DMA a une durée stable ;
  - deux lancements donnent les mêmes durées.
- **RavenNDS : options.**
  - **Disposition des écrans**, appliquée en jeu :
    - haut puis bas (par défaut) ;
    - côte à côte (512 × 192) ;
    - bas puis haut ;
    - écran du haut seul, ou du bas seul.

    La nouvelle géométrie est donnée au frontend. Le crayon suit l'écran du bas où qu'il soit ; l'écran du haut seul n'a pas d'écran tactile.
  - **Langue de la console**, appliquée au chargement du jeu et au redémarrage : automatique, ou l'une des six langues du DS. Automatique prend la langue du frontend, l'anglais pour une langue que le DS ne connaît pas, et le français, comme avant, si le frontend ne la donne pas. Le cœur écrit la langue choisie dans les réglages utilisateur du firmware, en Flash comme en RAM (`Machine(SharedRom, UserSettings)`).

  Sans option choisie, Pokémon Perle donne, en local, les mêmes images, le même son et les mêmes états qu'avant.
- **RavenNDS : RetroAchievements.** RavenNDS se déclare prêt pour RetroAchievements et donne à RetroArch la mémoire du DS, aux adresses de la table de rcheevos : la RAM principale (4 Mio, à 0x02000000) et la DTCM (16 Kio, à l'adresse conventionnelle 0x0E000000). La RAM principale est aussi `RETRO_MEMORY_SYSTEM_RAM`, et le fichier d'information annonce la carte (`memory_descriptors = "true"`).
  - **Sans copie** : c'est la mémoire même de la machine. La machine neuve d'un redémarrage ou d'un état relu reprend ses tampons (`Machine::take_memory_of`, `Machine::main_ram`, `Machine::dtcm`), dont l'adresse ne change donc pas. Coût : rien par image, une copie de 4 Mio par redémarrage ou état relu (de 0,2 à 0,6 ms sur un PC).
  - Une écriture du frontend dans cette mémoire atteint le jeu.
  - En local, sur Pokémon Perle : images, son, états et SAVE_RAM identiques à ceux d'avant ; `rc_libretro`, le code de rcheevos de RetroArch, y trouve les trois régions de la table DS et lit, après un redémarrage et un état relu, la mémoire de l'état par ses pointeurs du début.

  Détail dans [docs/retroachievements.md](docs/retroachievements.md).
- Tests :
  - `libretro_nds_screens` (nouveau) : image et zone tactile des cinq dispositions ;
  - `libretro_smoke_nds` : options déclarées, passage côte à côte en jeu, langue d'une ROM qui l'affiche ; carte mémoire de RetroAchievements, `SYSTEM_RAM`, écritures de l'hôte lues par le jeu, adresses et contenu au redémarrage et à l'état relu ;
  - `nds_raven_machine` : réglages utilisateur en RAM et dans la Flash du firmware ; une machine qui en remplace une autre garde ses tampons de mémoire.
- **RavenNDS : le couvercle.** L2 ferme ou ouvre le couvercle, à chaque appui, avec un message à l'écran ; R2 reste libre pour le micro. Fermé, les écrans sont noirs et le crayon ignoré. Le couvercle suit la machine : un état relu le remet comme il y était, un redémarrage l'ouvre.
- **Cœur NDS : la veille** (GBATEK, « HALTCNT », « BIOS Halt Functions »). `HALTCNT` en mode 3, `Sleep` (SWI 07h) et `CustomHalt` (SWI 1Fh, C0h) de l'ARM7 arrêtent toute la machine : les deux CPU, les écrans, les timers et le son. Avant, la veille comptait comme un Halt de l'ARM7, et l'ARM9 continuait de tourner. Pokémon Perle, couvercle fermé plus de 20 images, renvoyait alors l'ARM7 en veille dès son réveil, et ne se réveillait jamais.
  - **Réveil** : quand IE ET IF de l'ARM7 n'est plus nul, comme pour Halt. Les causes possibles en veille sont le couvercle ouvert (IRQ 22), un bouton choisi par KEYCNT (IRQ 12) et l'interruption de l'horloge (IRQ 7).
  - **Pour l'hôte**, une image de veille dure toujours une image : `run_frame` rend une image de silence et garde la dernière image (`Machine::asleep`, `Machine::lid_closed`).
  - **L'horloge temps réel continue**, de changement en changement : une impulsion de début de minute de 7,9 ms, plus courte qu'une image, lève aussi l'IRQ 7.
  - `CustomHalt` écrit désormais son paramètre dans HALTCNT : 80h, Halt ; C0h, veille ; 00h, rien. 40h, le mode GBA, n'est pas modélisé.
  - En local, sur Pokémon Perle, depuis trois états réels : réveil après 5 à 600 images de couvercle fermé, rétroéclairage et haut-parleurs rallumés, le jeu reprend. 600 images de veille avancent l'horloge de 10 secondes. Sans couvercle fermé, mêmes images, même son et mêmes états qu'avant, sur 4 000 images depuis le démarrage et 600 depuis trois états réels.
- Tests :
  - `nds_raven_sleep` (nouveau) : `Sleep`, `HALTCNT` et `CustomHalt` ; rien n'avance en veille ; une image de silence ; réveil par le couvercle, par le clavier selon KEYCNT et par l'impulsion de l'horloge ; réveil immédiat si IE ET IF n'est pas nul, que le jeu se rendorme ou non ; entrée en veille au milieu d'une image, dont le reste passe en veille ; état pris en veille, relu dans les deux dispositions et suivi du même réveil ;
  - `libretro_smoke_nds` : L2 et son message, écrans noirs, crayon ignoré, couvercle tenu par un état relu, ouvert par un redémarrage ; un jeu en veille, écrans noirs et silence, réveillé par le couvercle.
- **Cœur NDS : le contrôleur Wi-Fi** (`wifi/`, d'après GBATEK, « DS Wifi »). Pokémon Perle ne reprenait pas une partie sauvegardée : dès qu'une sauvegarde existe, son menu principal initialise la Wi-Fi et vérifie ses puces. Les ports, lus à 0, faisaient échouer cette vérification, et le jeu attendait sans fin sur un écran noir. Le contrôleur répond désormais comme celui du DS d'origine, sans rien émettre ni recevoir :
  - **les ports** de 4808000h à 4808FFFh : bits inscriptibles, valeurs initiales, miroirs (1000h, 6000h, 7000h, régions WS0 et WS1), ports inutilisés lus FFFFh, ports en écriture seule lus comme leur miroir, remises à zéro de W_MODE_RST ;
  - **la RAM de 8 Kio** (4804000h) et les tampons circulaires : W_RXBUF_RD_DATA et W_TXBUF_WR_DATA, avec BEGIN, END, GAP, GAPDISP, leurs compteurs et les IRQ 8 et 9 ;
  - **les interruptions** : W_IF, W_IE et W_IF_SET. L'IRQ 24 de l'ARM7 est demandée quand W_IF ET W_IE passe de 0 à une valeur non nulle ;
  - **la veille** : réveil demandé par W_POWERSTATE (IRQ 11), veille et réveil forcés par W_POWERFORCE et W_POWERACK ;
  - **les puces** : la bande de base MM3155 (W_BB_CNT, identifiant 6Dh, registres en lecture seule) et la radio RF9008 (registres de 18 bits, remise à zéro par le registre 1Fh) ;
  - **le compteur de microsecondes** W_US_COUNT, sans dérive, et **W_RANDOM**, sa suite de 5FDh valeurs ;
  - **POWCNT2 bit 1**, qui coupe ces ports, et **WIFIWAITCNT** (30h, comme le laisse le firmware).

  Pas encore : l'émission et la réception de trames, les balises et leurs minuteries (W_BEACON_COUNT, W_US_COMPARE, W_POST_BEACON), le mode multijoueur, les statistiques, W_RAM_DISABLE et les temps d'attente de WIFIWAITCNT.
  - En local, sur Pokémon Perle : démarrage à froid avec une sauvegarde, écran titre, menu principal avec « CONTINUER », et la partie reprend là où elle a été sauvegardée. L'état pris ensuite, de version 3, se relit et redonne les mêmes 300 images et le même son. Sans sauvegarde, et depuis cinq états réels, le jeu ne touche pas à la Wi-Fi : mêmes images, même son, mêmes états et même sauvegarde qu'avant, sur 4 000 images depuis le démarrage et 600 depuis chaque état.
- Tests :
  - `nds_raven_wifi` (nouveau) : valeurs initiales, masques, miroirs et ports inutilisés ; RAM ; IRQ 24 au passage de 0 à non nul ; veille et réveil ; remises à zéro de W_MODE_RST ; puces BB et RF ; tampons de réception et d'émission ; compteur de microsecondes ; W_RANDOM, sa période mesurée sur la suite du port et ses valeurs 4 000 cycles plus loin ; accès par le bus de l'ARM7 (POWCNT2, mots, octets, STRB ignoré, WIFIWAITCNT) ; état de version 3 relu dans les deux dispositions et pris en veille, version 2 relue en veille et version 1 relue, toutes deux avec la Wi-Fi à la mise sous tension ; WIFIWAITCNT lu sans changer la version 1 ; états de la Wi-Fi faux, refusés ou relus sans accès hors limites, et compteur de microsecondes daté après l'horloge de l'ARM7 refusé.
- **Cœur NDS : le rendu 3D sur un second fil** (`ppu/raster/render_thread.hpp`), le premier fil d'exécution de RavenCore. Lancé à la ligne 214, il trace l'image 3D par bandes de 8 lignes pendant que les CPU avancent, et la machine attend chaque ligne au moment de l'afficher. L'image reste, octet pour octet, celle d'un rendu fait d'un bloc à la ligne 214 :
  - les registres du rendu et DISP3DCNT sont recopiés au lancement, car le CPU peut les écrire pendant le rendu ;
  - la machine attend tout le rendu avant SWAP_BUFFERS, qui remplace la RAM de rendu, avant une écriture de VRAMCNT, seule à changer les textures et leurs palettes, et avant un état instantané ;
  - sans fil (option de RavenNDS, ou fil impossible à créer), le rendu se fait d'un bloc, comme avant.

  Sur la machine de développement (4 cœurs), une scène synthétique où l'ARM9 ne s'arrête jamais passe de 51,5 à 77,3 images/s (+50 %) quand le rendu prend le tiers du temps, et de 20,0 à 24,3 (+21 %) quand il en prend les trois quarts. Un premier essai, le rendu de l'image entière attendu à la ligne 0, ne gagnait que 1 à 5 % : il ne recouvrait que le V-Blank, la partie la moins chargée de l'image. Pokémon Perle n'a pas encore été mesuré avec le fil, ni aucun téléphone.
- **RavenNDS : option « Rendu 3D sur un second fil »** (`ravenemu_nds_render_thread`, catégorie Image), activée par défaut et appliquée en jeu.
- Tests :
  - `nds_raven_render_thread` (nouveau) : deux machines jouent la même scène (DMA de géométrie, textures, translucides, contours, brouillard), l'une avec le fil, l'autre sans. Images et états restent identiques, avec CLEAR_COLOR et VRAMCNT écrits pendant le rendu, un état pris pendant le rendu, puis relu dans une machine dont le rendu est en cours, et le fil coupé puis rendu en jeu. Des registres changés juste après le lancement ne changent pas l'image. Chaque attente retirée ou décalée d'une ligne fait échouer le test, et ThreadSanitizer n'y trouve aucune course ;
  - `libretro_smoke_nds` : l'option déclarée ; sans le fil puis avec, mêmes images, même son, même état.
- **RavenNDS : codes de triche Action Replay DS** (`cheats/action_replay.hpp`, d'après GBATEK, « DS Cart Cheat Action Replay DS »), depuis le menu **Codes de triche** de RetroArch. Une entrée compte une ou plusieurs lignes `XXXXXXXX YYYYYYYY`, séparées par des « + », des espaces ou des retours à la ligne ; l'identifiant du jeu qui ouvre une liste est ignoré.
  - **Les codes de GBATEK, sauf C4** : écritures (0, 1, 2) ; conditions sur un mot ou sur un demi-mot masqué (3 à A), sur l'offset quand l'adresse est nulle, comme la version 1.54 ; ENDIF (D0), sur 32 niveaux ; pointeur (B) ; boucles FOR et NEXT, avec ou sans remise à zéro (C0, D1, D2) ; compteur (C5) ; registres offset et datareg (C6, D3 à DC) ; copies depuis le code (E) et depuis l'offset (F).
  - **Au début de chaque V-Blank**, comme par un Action Replay DS accroché au programme de l'ARM7 : les codes voient la RAM principale et la WRAM, ni la VRAM, ni les TCM, ni les E/S. Rien ne s'exécute pendant la veille.
  - **Ce que GBATEK ne dit pas, RavenCore le choisit** : chaque code a ses propres registres, remis à zéro à chaque image, et seul le compteur de C5 continue ; un IF sauté sous une condition fausse compte comme un niveau, que son ENDIF referme ; une adresse de 16 ou 32 bits non alignée est alignée en dessous ; un code s'arrête après 2²⁰ étapes par image.
  - **Refusés, avec leur raison à l'écran** : un mot qui n'a pas 8 chiffres hexadécimaux, une ligne incomplète, un type inconnu, le code C4 (l'adresse de la liste dans l'appareil, qui n'existe pas ici) et un code E sans tous ses octets. Les codes Codebreaker DS ne sont pas reconnus.

  Les codes restent après un redémarrage et un état relu, mais ne font pas partie des états. Ils n'ont pas encore été essayés en jeu. Le fichier d'information de RavenNDS annonce désormais les codes de triche.
- Tests :
  - `nds_raven_cheats` (nouveau) : lecture des codes et refus ; chaque type de code sur une mémoire de test, IF imbriqués sous une condition fausse, boucles, compteur, copies et limite d'étapes ; sur une machine, la RAM principale et ses miroirs, la WRAM de l'ARM7, les E/S laissées intactes, les registres propres à chaque code et la veille ;
  - `libretro_smoke_nds` : un code appliqué à chaque image et après un redémarrage, un code refusé et son message, un code désactivé, la liste vidée.
- **RavenNDS : cartouches à infrarouge** (`infrared/cartridge_infrared_port.hpp`, d'après GBATEK, « DS Cart Infrared Cartridge SPI Commands »). Les jeux dont le code commence par « I » (Pokémon HeartGold et SoulSilver, Noir et Blanc, Noir 2 et Blanc 2) gardent leur sauvegarde derrière une puce infrarouge, qu'ils atteignent par un préfixe 00h. RavenNDS prenait ce préfixe pour une commande de la sauvegarde : ces jeux ne pouvaient sans doute pas sauvegarder.
  - **La puce** transmet à la sauvegarde tout ce qui suit le préfixe 00h, rend sa version (AAh) à la commande 08h, et ne reçoit ni n'émet rien par infrarouge : aucun podomètre ni autre console n'est en face.
  - **L'identifiant de puce** de ces cartouches porte le drapeau infrarouge (bit 0 du 3e octet), comme celui des vraies cartouches.
  - **Ce que GBATEK ne dit pas, RavenCore le choisit** : la puce rend 00h pendant l'octet de commande et hors de ses réponses ; sa mémoire (commandes 03h à 07h) n'est pas modélisée.

  Pas encore essayé en jeu.
- Tests :
  - `nds_raven_cartridge_infrared_port` (nouveau) : chaque commande de la puce, la sauvegarde atteinte par le préfixe et sourde sans lui ; derrière le SPI de la cartouche, la détection du type de sauvegarde malgré le préfixe et la puce relâchée en quittant le mode SPI ; l'identifiant de puce, en RAM après le démarrage direct ; l'état de version 4 pris au milieu d'une lecture, relu dans ses deux dispositions ; un état d'avant la puce, relu sans elle, et une version 3 à drapeau infrarouge, refusée ;
  - `nds_raven_wifi` : la version 5 de l'état, et non plus la 4, est refusée.

### Modifié

- **Rendu 3D NDS par bandes de lignes**, sans changement de comportement : le rasteriseur trace les lignes d'un intervalle, avec les mêmes fragments que le polygone entier, et les contours et le brouillard s'appliquent à un intervalle de lignes ; `Renderer::begin` puis `Renderer::advance` font le rendu par bandes. Sur 21 scènes synthétiques (7 réglages de DISP3DCNT, 11 000 polygones dont des translucides, des ombres, des fils de fer et des polygones aplatis), images et états sont identiques à ceux d'avant, et des bandes de 1, 7, 16 ou 48 lignes donnent les mêmes points qu'un rendu d'un bloc. Le rendu coûte 1,2 % d'instructions de moins : chaque ligne ne calcule plus que ses deux bords.
- **Mêmes noms de dossiers dans les trois cœurs**, sans changement de comportement. Un composant présent dans plusieurs cœurs porte désormais le même nom de dossier dans chacun :
  - GB/GBC : `interrupt/` et `timer/` deviennent `interrupts/` et `timers/` ; le DMA de l'OAM et le HDMA passent de `memory/` à `dma/` ;
  - GBA : les puces de sauvegarde passent de `save/` à `cartridge/` ;
  - DS : `sound/` et `gpu/` deviennent `apu/` et `ppu/`.

  Les fichiers gardent leur nom. La règle et la table des noms sont dans CONTRIBUTING.md et AGENTS.md. En Release, les bibliothèques construites sont identiques octet pour octet avant et après.
- **Options Libretro communes aux trois cœurs** (`libretro/src/common/core_options`), sans changement de comportement : la déclaration des options (v2 par catégories, ou liste simple pour un frontend plus ancien) quitte l'adaptateur de RavenGBC et RavenGBA, et RavenNDS s'en sert aussi. Les 64 scénarios du harnais d'équivalence (options v2 et anciennes, ROM de test GB, GBC et GBA, Pokémon Perle en local) donnent les mêmes empreintes avant et après.
- **Frontières internes, sans changement de comportement** :
  - `Bus7` du DS n'inclut plus `Bus9` : les deux types de fonctions de rappel passent dans `memory/bus_hooks.hpp` ;
  - la lecture du slot GBA vide, écrite deux fois, devient `memory/gba_slot.hpp` ;
  - le champ `Object::index` du rendu DS, jamais lu, est retiré, ainsi que le test de `mosaic` toujours vrai du rendu texte GBA.

  Les tests passent, dont les ROM de test GBA publiques. Sur Pokémon Perle, en local, les images, le son et les états restent identiques. Le coût est nul : 3 instructions de plus sur 40 images.
- **CMake** :
  - l'option `RAVENEMU_BUILD_LIBRETRO` nomme les trois cœurs, dont RavenNDS ;
  - `RAVENEMU_NDS_HOMEBREW` s'arrête sur un message clair en compilation croisée sans `CMAKE_CROSSCOMPILING_EMULATOR`, car son générateur de ROM doit tourner sur l'hôte.
- **RavenNDS : relecture d'état et redémarrage bien plus rapides.** Les machines d'une partie partagent désormais la ROM, qui n'est jamais modifiée (`SharedRom`), au lieu d'en recevoir chacune une copie. L'empreinte de la ROM est reprise sans comparer ses octets. La machine neuve ne remplace toujours l'ancienne qu'une fois l'état accepté.

  Mesures sur Pokémon Perle (64 Mio), en local, médiane et p95 sur 40 essais :
  - `retro_unserialize` : 54,5 / 65,8 ms → 3,6 / 5,3 ms ;
  - `retro_reset` : 41,7 / 51,1 ms → 1,4 / 1,8 ms ;
  - allocations par restauration : 71,3 Mio → 7,3 Mio ;
  - mémoire résidente maximale : 17 Mio de plus au fil des relectures avant, plus rien maintenant.

  Avant ce changement, copier la ROM prenait 32 ms et la comparer 8 ms ; lire l'état prend 2,4 ms. Par l'interface Libretro, horloge figée, les images, le son, les états et SAVE_RAM restent identiques sur 4 600 images, avec quatre relectures et un redémarrage. Test : `nds_raven_machine`, une machine sur la ROM partagée d'une autre.
- **Adaptateurs Libretro découpés par composant**, sans changement de comportement. `libretro/src/libretro.cpp` (1 189 lignes) devient :
  - `libretro/src/common/`, partagé par RavenGBC, RavenGBA et RavenNDS : les rappels du frontend, le journal et les messages (`frontend`), et le format des états « RVL » (`state_container`), que RavenNDS reprenait à part ;
  - `libretro/src/gameboy/`, l'adaptateur de RavenGBC et RavenGBA, un fichier par composant : session (`adapter.hpp`), options, capteurs, manette, image, son, succès, codes de triche, jeu (chargement, sauvegardes, boot ROM et BIOS) et l'interface C (`libretro.cpp`) ;
  - `libretro/src/nds/`, RavenNDS.

  Les symboles C++ des adaptateurs restent cachés dans leur bibliothèque sur tous les systèmes, macOS compris ; seule l'interface Libretro en sort, comme avant. Pour le vérifier, l'ancienne et la nouvelle bibliothèque ont été menées par la même interface, l'horloge figée, sur 64 scénarios, avec les ROM de test publiques GB, GBC et GBA et, en local, Pokémon Perle. Les scénarios couvraient les options v2 et anciennes, leur changement en jeu, les capteurs, la vibration, les boutons et le stick, le câble link, les codes de triche, les états (refus compris), le redémarrage, SAVE_RAM et la carte mémoire. Images, son, états, mémoire, messages et journal sont identiques. Le coût est nul : moins de 0,01 % d'instructions en plus.
- **Cœur NDS : 13 % d'instructions en moins dans une ville en 3D, aux résultats identiques.** Sur Pokémon Perle, en local, à Féli-Cité (la ville en 3D en haut, la Pokémontre en bas), pour 120 images depuis le même moment : 189,3 → 164,9 millions d'instructions par image. Sur la machine de développement, 1 200 images y prennent 20,5 s de calcul au lieu de 22,9 (meilleur de quatre passes, chargement de la ROM compris) : environ 59 images/s au lieu de 52. Images, son et état final restent identiques, empreintes comparées sur 600 images depuis neuf moments du jeu (démarrage, combats, sauvegarde, villes). Cinq changements y contribuent :
  - **découpage des polygones** : deux tampons gardés d'un polygone à l'autre, au lieu de vecteurs alloués à chaque face du volume de vue ;
  - **fonds texte** : une tuile à la fois ; une ligne de tuile nulle donne d'un coup ses points vides ;
  - **composition** : le second calque d'un point, qui ne sert qu'à la transparence, n'est cherché que si le premier peut se mélanger ;
  - **FIFO de géométrie** : son tube de quatre entrées passe dans un vecteur, au même format d'état ;
  - **textures** : le texel du point précédent resert quand s / 16 et t / 16 ne changent pas.

  Tests ajoutés pour les cas que les mutations montraient sans couverture : tuile de 256 couleurs dont seule la moitié droite est opaque, tuile coupée au bord droit par le défilement, texture tournée où t change le long d'une ligne.
- **Cœur NDS encore plus rapide, aux résultats identiques**, dans la 2D et les textures. Sur Pokémon Perle, en local, pour 40 images depuis les trois mêmes moments du jeu, les instructions par image baissent encore :
  - de 22 % (49,5 → 38,8 millions) à l'image 600 ;
  - de 5 % (158 → 150 millions) sur l'écran-titre en 3D ;
  - de 17 % (62,9 → 52,5 millions) dans l'introduction.

  Depuis le début de ces optimisations, la baisse atteint 48 %, 22 % et 44 %. Images, son et état final restent identiques sur 300 images depuis chaque moment (empreintes). Trois changements y contribuent :
  - **fonds texte** : l'entrée de la carte et la ligne de la tuile sont lues une fois par colonne de 8 points, au lieu d'une fois par point ;
  - **composition** : un seul parcours des fonds triés par priorité, l'objet inséré à sa place, au lieu des quatre priorités pour chaque point ;
  - **textures** : les paramètres d'une texture sont décodés une fois par polygone.

  Tests ajoutés pour les cas que les mutations montraient sans couverture : moitié droite d'une tuile en 256 couleurs, retournement vertical des tuiles d'un fond texte, et seconde cible sous un fond transparent.
- **Cœur NDS plus rapide, aux résultats identiques.** Sur Pokémon Perle, en local, pour 40 images depuis trois moments du jeu, les instructions par image baissent :
  - de 34 % (74,9 → 49,5 millions) à l'image 600 ;
  - de 18 % (192 → 158 millions) sur l'écran-titre en 3D ;
  - de 33 % (94,5 → 62,9 millions) dans l'introduction.

  Le temps par image baisse dans les mêmes proportions : 5,2 → 3,5 ms, 14,7 → 11,5 ms et 6,7 → 4,6 ms sur la machine de développement. Images, son et état final restent identiques sur 300 images depuis chaque moment (empreintes). Trois optimisations y contribuent :
  - **tracé des polygones** : plus d'allocation par polygone ni par ligne. La perspective se simplifie exactement quand les deux bouts ont le même w. Les six divisions d'un point, par le même nombre, passent par un seul inverse en double, corrigé d'au plus une unité : c'est le quotient de `/`, au bit près (`ppu/raster/exact_division.hpp`) ;
  - **2D** : l'ordre des fonds et l'absence de fenêtre sont établis une fois par ligne. La conversion en ARGB8888 passe par une table de 32 intensités, calculée une fois par ligne et vérifiée sur toutes les couleurs et tous les réglages de luminosité ;
  - **VRAM** : une page vue par une seule banque se lit et s'écrit directement.

  Tests ajoutés pour les cas que les mutations montraient sans couverture : perspective aux deux bouts colorés, profondeur en W exacte, objet de priorité 1 devant un fond de priorité 2, luminosité à moitié, et 1 000 000 de divisions comparées à `/`.
- **RavenGBA n'est plus marqué expérimental.** RetroArch l'affiche sous le nom « RavenGBA », au lieu de « RavenGBA (experimental) », et son fichier d'information sous « Nintendo - Game Boy Advance (RavenGBA) ». Le README le range, comme RavenGBC, parmi les cœurs avancés.

  RetroArch nomme d'après le cœur les dossiers des sauvegardes et des états quand l'option « Trier par cœur » est active, ainsi que les remaps et les surcharges de configuration. Ceux qu'il a rangés sous « RavenGBA (experimental) » sont à déplacer dans le dossier « RavenGBA ». Les fichiers ne changent pas.

### Corrigé

- **NDS : une DMA de géométrie laissée en route reprend.** Un départ de la DMA de géométrie (mode 7) envoie au plus huit fois 112 mots. Quand le moteur, plus rapide qu'elle, avait tout exécuté avant la fin de la liste, il se reposait sans événement à venir : la DMA restait active, ses derniers mots jamais envoyés, et SWAP_BUFFERS avec eux. Une liste de sommets de plus de 896 mots suffisait, et l'image 3D ne changeait plus. Le moteur au repos, son FIFO à moins de la moitié et une DMA de géométrie encore active, la DMA reprend désormais un cycle après le temps du moteur. Sur les scènes synthétiques qui ne bloquaient pas, images et états ne changent pas. Test : `nds_raven_machine`, 999 mots de VTX_16, qui échoue sans ce correctif.
- **3D NDS : un quadrilatère croisé ne dépasse plus les 10 sommets d'un polygone.** GBATEK range les quadrilatères croisés parmi les formes interdites (« Prohibited Quad shapes »), sans dire ce que fait la console. Découpé par les faces du volume de vue, un tel quadrilatère peut donner plus de 10 sommets : RavenCore les écrivait alors au-delà du tableau des sommets du polygone. Il ne le garde plus ; GBATEK étant muet, c'est un choix de RavenCore. Test : `nds_raven_polygons`, un quadrilatère croisé qui donne 11 sommets, puis un quadrilatère ordinaire, gardé.
- **3D NDS : arrondi du Y des sommets.** GBATEK (« VIEWPORT ») donne `(y + w) × hauteur / 2w + Y1`, Y montant depuis le bas, sans dire comment arrondir. RavenCore tronquait vers le bas de l'écran ; les captures d'une console dans polyrastertest montrent une troncature dans le sens du balayage, de haut en bas. Un sommet entre deux lignes remonte donc d'une ligne. Un sommet qui tombe juste ne bouge pas : un polygone plein écran couvre toujours ses 192 lignes.
  - En local, sur polyrastertest, tests 1 à 37 (les seuls que ses captures permettent de lire) : de 6 250 à 2 586 points faux, et les tests 2 et 5 réussissent. Sur Pokémon Perle, depuis le démarrage et six états réels, 600 images chacun : son et sauvegarde inchangés, et un état relu redonne les mêmes images ; certains bords de la 3D montent d'une ligne.
  - Test : `nds_raven_polygons`, un Y qui tombe juste et deux qui s'arrondissent vers le haut, de part et d'autre du centre. Le polygone d'un point décale désormais son troisième sommet vers le bas, pour rester sur une seule ligne.
- **Son NDS : la rampe de `SoundBias` ne donne plus un signal continu.** La sortie retirait 200h, quel que soit le biais. Les jeux baissent le biais à 0 avant la veille ; c'est le cas de Pokémon Perle quand le couvercle se ferme. La sortie tombait alors à -32768 et y restait. Elle retire désormais le biais lui-même, comme une sortie couplée en alternatif : la rampe ne s'entend plus. Au biais habituel de 200h, rien ne change. À 0, la moitié négative du signal est écrêtée.
  - Test : `nds_raven_sound`, sortie aux biais 0, 200h, 380h et 3FFh, bornée à -200h..1FFh, et rampe muette.
- **Câble distant : un transfert en attente n'est plus oublié au changement de machine.** Un octet (GB/GBC) ou un transfert (GBA) du partenaire peut attendre que cette console atteigne son cycle. Si la machine changeait à ce moment (état relu, redémarrage, ROM chargée, câble retiré), il était oublié sans réponse. Le partenaire, qui attend chaque réponse en temps réel, restait alors bloqué jusqu'au débranchement. Il reçoit maintenant sa réponse sur-le-champ, comme d'une console sans câble : 0xFF en GB/GBC, les lignes au repos en GBA.
- **Libretro sur macOS : seuls les 25 points d'entrée sortent des cœurs.** Sur Linux et Android, un script de version ne laissait sortir que `retro_*`. ld64 n'avait pas cette règle : les symboles C++ des moteurs sortaient donc des `.dylib` et pouvaient entrer en conflit avec un autre cœur du même frontend. L'édition de liens limite désormais les exports à `_retro_*`. La CI macOS vérifie les deux architectures de chaque bibliothèque, et la CI Linux le compte de 25.
- **États GB/GBC : l'avance du câble distant survit à un état relu.** Entre deux images, la console peut jouer une partie de l'image suivante pour qu'un octet du partenaire n'attende pas. Cette avance manquait à l'état : relu, il faisait jouer l'image suivante en entier au lieu du reste. La cadence des images se décalait alors une fois, jusqu'à une image entière. L'état la garde désormais (voir « Compatibilité des états instantanés »).
- Tests :
  - `gbc_remote_link_state` (nouveau), par l'API publique :
    - un octet en attente, puis un état relu, un redémarrage ou le câble retiré ;
    - l'avance gardée par l'état, et une avance hors de l'image refusée ;
  - `gba_raven_hardware` : la machine oubliée ou détachée ;
  - `nds_raven_machine` : le slot GBA vide, à ses deux propriétaires et en trois largeurs.
- **États NDS : relecture sûre.** Un état faux ou forgé pouvait lire hors d'un tableau, diviser par zéro ou bloquer `run_frame`, qui ne finissait plus aucune image. Il est désormais refusé par `SaveStateError`. Les contrôles ajoutés portent sur :
  - **la géométrie** : les commandes groupées doivent être connues ; l'index reste dans le groupe ; seule la commande en cours attend des paramètres, au plus son nombre. Avant, un état faux lisait au-delà des quatre commandes. Les entrées de la file doivent elles aussi être connues, et le FIFO n'est jamais derrière un tube vide ;
  - **la rampe du biais du son** : une rampe en cours a un pas non nul, puisqu'elle divise par ce pas, et un biais de 10 bits ;
  - **les timers** : un compteur de 16 bits et un reste du prédiviseur sous 1024 ;
  - **les dates** :
    - le prochain événement de l'écran est celui de la phase en cours et tombe dans la ligne qui suit ;
    - le son, les timers et les deux CPU ont au plus une image de retard, un échantillon pour le son ;
    - aucune date ne dépasse 2^60 cycles.

    Les dates d'un état réel, pris entre deux tranches de temps, respectent toujours ces bornes.
- **Timers NDS : prédiviseur changé pendant que le timer tourne.** Le reste de l'ancien prédiviseur pouvait dépasser les ticks restants. La date du prochain débordement passait alors dans le passé et la machine bloquait. Désormais, le débordement vient au cycle suivant. Images, son et états de Pokémon Perle restent identiques, testés en local sur 4 000 images depuis le démarrage et sur 600 images depuis trois états réels.
- **RavenNDS : SAVE_RAM à la relecture d'un état.** Quand l'état porte une puce déjà détectée, SAVE_RAM reprend son contenu, complété par des 0xFF, et la puce s'y adosse de nouveau. Avant, la fin de SAVE_RAM gardait l'ancienne sauvegarde. Une Flash provisoire qui devenait ensuite une EEPROM de 128 Kio reprenait donc des données périmées. Un état pris avant la détection laisse SAVE_RAM telle quelle, comme avant.
- Tests :
  - `nds_raven_state`, sur 4 et 8 octets d'index :
    - chacune des nouvelles bornes ;
    - les deux dispositions du format v1, relues l'une dans l'autre à l'identique et suivies de la même image ;
    - les dates : chacune laissée deux images en arrière est refusée ; les limites (une image, un échantillon, la ligne suivante, 2^60) sont testées à un cycle près ;
  - `nds_raven_state_mutation` (nouveau) : sur un état actif, chaque mot est remplacé par une valeur piège (0, FFFFFFFFh, 80000000h…). Il y a 2 388 essais, et 652 sous ASan. L'état doit être refusé, ou bien relu puis mené jusqu'au bout d'une image ;
  - `nds_raven_hardware` : prédiviseur changé pendant que le timer tourne ; événement attendu de l'écran ;
  - `libretro_smoke_nds` : Flash provisoire devenue EEPROM après un état, et fin de SAVE_RAM remise à 0xFF.

### Compatibilité des états instantanés

- Premier format des états NDS (version 1). Le format GBA ne change pas.
- **NDS, version 2**, seulement pour un état pris pendant la veille : la version 1, suivie d'un octet de veille. Tout autre état garde la version 1, que les versions précédentes relisent. Les deux versions se relisent, dans leurs deux dispositions.
- **NDS, version 3**, seulement pour un état pris après que le jeu s'est servi de la Wi-Fi : la version 2, suivie de l'état du contrôleur Wi-Fi (12,3 Kio). Tout autre état garde la version 1 ou 2. Les trois versions se relisent ; une version 1 ou 2 remet la Wi-Fi à la mise sous tension. Un état de version 3 dont le compteur de microsecondes est daté après l'horloge de l'ARM7 est refusé : ce compteur resterait figé.
- **NDS, version 4**, seulement pour les cartouches à infrarouge : la version 3, suivie de l'état de la puce infrarouge (3 octets). Les états des autres jeux ne changent pas. Les quatre versions se relisent. Un état écrit avant ce changement garde l'identifiant de puce de son démarrage, sans le drapeau infrarouge : la cartouche y reste sans puce infrarouge, comme avant, jusqu'au redémarrage du jeu. Une version 1 à 3 qui porte ce drapeau est refusée.
- **GB/GBC, format 13**, seulement pour un état pris pendant que le câble distant joue d'avance l'image suivante. Le format ajoute cette avance, en cycles. Tout autre état garde le format 12, que les versions précédentes lisent. Les formats 10 à 13 se relisent tous.
- **Les deux dispositions de la version 1 sont gardées.** Les six index des files (FIFO de l'IPC, affichage depuis la RAM principale) prennent la taille de `size_t` : 8 octets sur une construction 64 bits, 4 sur une construction 32 bits (`armeabi-v7a`), soit 24 octets de moins. Chaque construction écrit sa disposition et relit les deux : la sienne d'abord, puis l'autre. Les états déjà écrits restent lisibles.
- Un état NDS incohérent (voir « Corrigé ») est désormais refusé. Les états réels de Pokémon Perle, rechargés 109 fois en 4 000 images à des instants décalés, ne le sont jamais.

### Documentation

- **Suites de test publiques du DS, en local** ([docs/nds_test_roms.md](docs/nds_test_roms.md)) :
  - armwrestler passe sur l'ARM9 ;
  - rockwrestler passe ses 23 tests : IPC, division et racine carrée, WRAMCNT, VRAMCNT, TCM, instructions ARMv4 et ARMv5 ;
  - gbe-plus-nds-tests passe ses 48 tests à verdict sur l'ARM9 : DMA, bits de IF, division et racine carrée, accès non alignés et miroirs de la mémoire, décalages Thumb, timers ;
  - arm7wrestler passe sur l'ARM7, sauf sa page « ARM V5TE ». Celle-ci compte sur la pile que bâtit le BIOS d'origine avant d'appeler son gestionnaire de débogage, et GBATEK ne décrit pas cette pile ; aucun jeu connu n'exécute d'instruction ARMv5 sur l'ARM7 ;
  - polyrastertest : ses captures ne se lisent que pour les tests 1 à 37 ; ce qui reste faux n'est pas dans GBATEK.

  Ces ROMs ne sont ni dans le dépôt ni dans la CI, et RavenCore ne reprend ni leur code ni leurs données.
- **Temps entre l'ARM9 et l'ARM7** ([docs/nds_timing.md](docs/nds_timing.md)) :
  - **le modèle** : l'ARM9 puis l'ARM7 avancent par tranches d'au plus 64 cycles, coupées par les événements ;
  - **ses conséquences** : sur un aller-retour, l'ARM9 voit la réponse de l'ARM7 jusqu'à une tranche trop tard ;
  - **les mesures de la sonde dans le cœur** : un aller-retour dure de 17 à 77 cycles ;
  - **l'effet de tranches plus courtes** : avec 32 cycles, le maximum tombe à 49 cycles pour 8 à 10 % d'instructions en plus par image ; avec 16 cycles, à 42 cycles pour 24 à 31 % de plus, sur Pokémon Perle, en local ;
  - **la marche à suivre sur une vraie console.**

  Le modèle ne change pas : la décision attend la référence matérielle.
- **README : le cœur Nintendo DS en aperçu.** RavenNDS entre dans le tableau des cœurs, avec une section « Nintendo DS (aperçu) » : les artefacts `ravenemu-nds-preview-*` de la CI, le démarrage sans BIOS ni firmware, les deux écrans, l'écran tactile, l'horloge, la sauvegarde de 1 Mio, les états, et ce qui manque encore. Les options, les codes de triche, RetroAchievements et le câble link y sont précisés comme propres à RavenGBC et RavenGBA, et les tests et limites du cœur DS sont ajoutés.
- **README remis au propre** : la partie RetroArch est découpée en sections (installation, console émulée et BIOS, options, sauvegardes et horloge GBA, vibration et capteurs, codes de triche, RetroAchievements, câble link). Il signale aussi le cœur Nintendo DS en cours d'écriture.
- **Carte de melonDS pour préparer le cœur NDS** ([docs/nds_melonds_map.md](docs/nds_melonds_map.md)). Elle décrit ses composants, son modèle temporel, sa carte mémoire et son démarrage. Elle propose aussi un découpage de `cores/nds/` et des étapes. C'est une lecture d'architecture, sans aucun code ni aucune donnée repris : GBATEK reste la référence matérielle. Les moteurs, l'API, Libretro et le format des états ne changent pas.

## 0.17.4 - 2026-11-21

Cette version corrige les palettes d'objets laissées par la boot ROM du DMG et documente ce qui bloque la suite de GBMicrotest : 355 de ses 513 tests passent, contre 353. L'API, Libretro, le GBA, la GBC et le format des états ne changent pas.

### Corrigé

- **OBP0 et OBP1 au démarrage sans boot ROM (DMG).** La boot ROM ne les écrit pas : ils lisent $FF, pas $00 (GBMicrotest, `poweron_obp0`, `poweron_obp1` ; Pan Docs les dit indéterminés). Un jeu qui affiche des objets sans régler ses palettes les dessine désormais comme sur la console mesurée.
- Test : palettes d'objets au démarrage ; il échoue sans le correctif.

### Reste à faire

- **GBMicrotest et Mooneye se contredisent sur LY.** Vus du CPU, GBMicrotest voit les bits de mode de STAT et son drapeau LY=LYC changer quatre points après LY sur toutes les lignes (`poweron_stat`, ligne 153 avec LYC=0 et LYC=153, `win*_b`, `ppu_sprite0_scx*_b`) ; Mooneye le voit sur les lignes d'allumage (`lcdon_timing-GS`), que RavenCore reproduit. Mais Mooneye fixe aussi, par ses interruptions, la chaîne mode 2 → mode 0 → LY (`intr_2_0_timing`, `hblank_ly_scx_timing-GS`, `intr_2_mode0_timing`, `intr_2_mode3_timing`, avec AGE `ly`) : STAT y montre le mode 0 252 points après LY, et GBMicrotest, qui lit LY et STAT au registre, 256. Les deux suites, mesurées sur DMG, diffèrent donc de quatre points sur l'instant où LY change par rapport au reste de la ligne, et l'instant où le CPU lit le bus s'annule dans cette mesure : aucune phase ni aucun retard ne satisfait les deux. Essais, tous écartés : retarder STAT de quatre points sur toutes les lignes et lever l'interruption mode 2 au début de la ligne (GBMicrotest 366, mais `intr_2_0_timing`, `intr_2_oam_ok_timing` et AGE `m3-bg-lcdc` échouent) ; retarder en plus l'interruption H-Blank de un à quatre points (jusqu'à 372, mais `hblank_ly_scx_timing-GS` échoue) ; lire le bus plus tôt dans le M-cycle (69 à 91 ROMs de la CI en échec). RavenCore suit Mooneye et AGE, vérifiés sur plusieurs consoles.

## 0.17.3 - 2026-11-21

Cette version corrige trois comportements de la Game Boy (DMG) que mesure GBMicrotest, une suite vérifiée sur console : 353 de ses 513 tests passent, contre 304. L'API, Libretro, le GBA et le format des états ne changent pas ; la GBC ne change que pour l'interruption H-Blank de la ligne d'allumage.

### Corrigé

- **Fausse interruption à l'écriture de STAT.** Sur DMG, écrire STAT lève une interruption en H-Blank, en V-Blank ou si LY=LYC, d'après l'état du PPU au début du M-cycle d'écriture. RavenCore la levait aussi en mode 2, et d'après la fin du M-cycle : un jeu qui configurait STAT pendant le scan OAM recevait une interruption de trop dès EI (GBMicrotest `stat_write_glitch`, `hblank_int_scx`).
- **Interruption H-Blank après l'allumage de l'écran.** La première ligne après l'allumage commence par un mode 0 partiel : STAT y lit bien le mode 0, mais l'interruption H-Blank n'arrive qu'à la fin du mode 3 de cette ligne. RavenCore la levait dès l'allumage (`int_hblank_nops`, `int_hblank_halt`). La GBC suit la même règle, faute de mesure contraire ; SameSuite et AGE n'en changent pas.
- **Position du PPU au démarrage sans boot ROM (DMG).** À l'entrée en $0100, la boot ROM laisse le PPU en V-Blank, à 60 points de la fin de la ligne 153 ; RavenCore le plaçait au début de la ligne 0. LY, STAT, l'OAM et la VRAM lus dans les premières lignes d'un jeu donnent désormais la valeur de la console au M-cycle près (`poweron_ly`, `poweron_stat`, `poweron_oam`, `poweron_vram`). La GBC garde sa position, faute de mesure.
- Tests : phase de la fausse interruption STAT, interruption H-Blank de la ligne d'allumage et position du PPU au démarrage ; chacun échoue sans son correctif. Les tests du PPU, 1 686 lignes, sont découpés par composant (`ppu_fetcher`, `ppu_object`, `ppu_line_timing`, `ppu_video_bus`, `ppu_state`, `post_boot`), selon la règle d'AGENTS.md.
- Performances : inchangées.

### Reste à faire

- **Interruption H-Blank, à deux points près.** Sur la console, elle arrive deux points plus tard que dans RavenCore : `hblank_int_scx`, `int_hblank_halt` et `int_hblank_incs` l'indiquent, comme les fins de mode 3 de `poweron_stat`. La retarder de deux points casse Mooneye (`intr_2_0_timing`, `hblank_ly_scx_timing-GS`) : l'écart vient d'ailleurs, sans doute de l'instant où le CPU échantillonne les interruptions dans un M-cycle. Avec la position mesurée du PPU au démarrage, quatre tests qui passaient échouent : `hblank_int_scx1_nops_a`, `scx2`, `scx5` et `scx6`. Ils encadrent l'interruption juste après le démarrage, avec leurs pendants `_nops_b`, qui passent désormais pour SCX 3, 4 et 7.
- **GBMicrotest.** Restent aussi la ligne 153 et LYC, les interruptions de V-Blank et de mode 2 lues dans IF, l'allumage de l'écran et la window (`win*_b`).

## 0.17.2 - 2026-11-21

Cette version corrige l'instant où le fetcher du fond de la Game Boy et de la Game Boy Color lit ses registres et la VRAM pendant le mode 3. Sur l'ensemble des tests Mealybug Tearoom et des tests AGE du mode 3, qui changent ces registres en cours de ligne, les pixels faux passent de 127 242 à 80 543 (−37 %) ; AGE `m3-bg-lcdc` passe sur Game Boy et rejoint la CI (261 ROMs). L'API, Libretro, le GBA et le format des états ne changent pas.

### Corrigé

- **Image : avance du fetcher.** Le fetcher ne pousse une tuile que dans une FIFO du fond vide (Pan Docs, *Pixel FIFO*). RavenCore la poussait dès qu'il n'y restait que huit pixels : le fetcher prenait une tuile d'avance de trop et lisait index, données et registres huit points trop tôt. La durée du mode 3 ne change pas. Mealybug Tearoom `m3_lcdc_bg_map_change` (de 1 984 à 700 pixels faux sur Game Boy, de 2 112 à 316 sur GBC), `m3_lcdc_tile_sel_change` (de 2 172 à 1 536, de 2 108 à 1 460), `m3_scx_high_5_bits` (de 342 à 84, de 277 à 19) et leurs variantes se rapprochent de l'attendu ; AGE `m3-bg-lcdc` passe sur Game Boy (sur GBC, de 5 120 à 256).
- **Image : SCY en cours de tuile.** Sur Game Boy, la ligne de la tuile suit SCY jusqu'à chacune des deux lectures de données ; sur GBC, elle reste celle de la lecture de l'index et des attributs. Une écriture de SCY est validée dès le premier point de son M-cycle, comme celles des palettes. `m3_scy_change` : de 9 698 à 1 431 pixels faux sur Game Boy, de 10 395 à 2 170 sur GBC ; `m3_scy_change2` (GBC) : de 535 à 204.
- **Image : carte de la window.** Le bit 6 de LCDC (carte de la window) est lui aussi validé dès le premier point du M-cycle, comme les bits 0 et 1 : `m3_lcdc_win_map_change` passe de 1 146 à 754 pixels faux sur Game Boy et de 1 084 à 700 sur GBC.
- Tests : avance d'une seule tuile du fetcher, ligne de tuile et SCY sur Game Boy et sur GBC, instant de validation de SCY et du bit 6 de LCDC ; chacun échoue sans son correctif.
- Performances : inchangées (−0,1 % d'instructions sur `cgb-acid2`).

### Modifié

- **Cœur GB/GBC : un fichier par composant.** Le PPU (1 553 lignes en un fichier), l'APU et le bus mémoire sont découpés par composant : fetcher du fond, fetcher des objets, rendu, RAM couleur, séquencement des lignes, bus vidéo, états instantanés ; canaux carrés, d'onde et de bruit ; DMA OAM et HDMA, devenus des classes. Le comportement ne change pas : les états instantanés internes, pris à des instants arbitraires, les images et le son de 54 exécutions, ainsi que les 688 mesures des suites publiques, sont identiques octet pour octet avant et après. Les performances aussi (±0,005 % d'instructions). La carte des fichiers est dans le [guide de contribution](CONTRIBUTING.md).

### Reste à faire

- **Mealybug Tearoom et AGE.** Pour les bits 3 et 4 de LCDC (carte et données du fond) et pour SCX, l'instant d'écriture qui rapproche Mealybug Tearoom de l'attendu éloigne AGE `m3-bg-lcdc` et `m3-bg-scx`, et inversement : RavenCore garde le sien en attendant un modèle qui satisfasse les deux. Les changements de WX en cours de ligne (`m3_wx_4_change`, `m3_wx_5_change`) comptent environ 200 pixels faux de plus, et AGE `m3-bg-scx` sur GBC 56 de plus : ils sont à reprendre avec le démarrage de la window. Restent aussi les objets au bord gauche de l'écran et, sur Game Boy, la ligne 0.

## 0.17.1 - 2026-11-21

Cette version poursuit le rapprochement du son de la Game Boy et de la Game Boy Color avec celui de la console : SameSuite passe de 47 à 51 tests sur 76. L'API, Libretro, le GBA et le format des états ne changent pas ; les 4 tests rejoignent la CI (260 ROMs).

### Corrigé

- **Son : départ du canal de bruit.** Après son déclenchement, le premier pas du LFSR arrive une période et un M-cycle plus tard ; deux M-cycles si le canal jouait encore. RavenCore le faisait arriver dès la fin de la première période : toute la suite pseudo-aléatoire avait un pas d'avance (SameSuite, `channel_4_lfsr_restart`, `channel_4_lfsr_restart_fast`, `channel_4_lfsr_7_15` ; `channel_4_lfsr`, `lfsr15` et `lfsr_15_7` passent toujours).
- **Son : canal 3 arrêté par son DAC.** Couper le DAC (NR30) vide le tampon d'échantillon : redémarré, le canal sort 0 jusqu'à son premier échantillon, au lieu de rejouer le dernier (`channel_3_restart_stop_delay`).
- Tests : délais de départ et de redéclenchement du bruit, et tampon du canal 3 vidé par son DAC ; chacun échoue sans son correctif. Le test qui compte quinze pas du LFSR tient compte du délai de départ.

### Reste à faire

- **SameSuite.** Le « zombie mode » (écritures NRx2 pendant qu'un canal joue) suit sur CGB-E une règle que ni Pan Docs ni les seize mesures de `channel_1_nrx2_glitch` ne permettent d'établir sûrement ; RavenCore garde son seul cas commun. Restent aussi l'alignement 1 MHz en double vitesse, le balayage du canal 1 et les délais du bruit selon sa fréquence (`channel_4_delay`, `channel_4_freq_change`, `channel_4_frequency_alignment`).

## 0.17.0 - 2026-11-21

Cette version rapproche le son et l'image de la Game Boy et de la Game Boy Color de ceux de la console, d'après deux suites de test publiques plus exigeantes que celles de la CI : SameSuite (47 tests sur 76 passent, contre 22) et Mealybug Tearoom (2 tests CGB sur 27, contre 0). L'API, Libretro et le GBA ne changent pas. **Le format des états GB passe à 12** : il garde le rapport cyclique de l'échantillon en cours des canaux carrés et un front du séquenceur audio à sauter ; les états aux formats 10 et 11 restent lisibles, un état au format 12 ne se recharge pas dans une version antérieure. C'est la raison de la version mineure : un projet qui consomme le paquet CMake demande `find_package(RavenCore 0.17)`. Les 56 tests de ces suites et des AGE test roms qui passent rejoignent la CI.

### Corrigé

- **Son : départ des canaux carrés.** Après son déclenchement, un canal carré attend une période et deux tops de 1 MHz (8 cycles) avant son premier échantillon ; un seul top s'il jouait encore, sans repartir du début de son cycle de service (SameSuite, `channel_1_delay`, `channel_1_restart`). RavenCore le faisait partir 8 cycles trop tôt : les registres PCM12 de la GBC, que lisent ces tests, l'exposaient, et chaque note des canaux 1 et 2 commençait 2 µs en avance. 15 tests SameSuite passent désormais.
- **Son : canal carré arrêté.** Arrêté (longueur écoulée, DAC coupé, balayage hors limites), un canal carré fige son minuteur et sa position dans le cycle ; seule l'extinction de l'APU (NR52) l'efface. Redéclenché, il repart de là avec le délai complet d'un départ. RavenCore laissait tourner le minuteur (`channel_1_stop_restart`, `channel_2_stop_restart`).
- **Son : rapport cyclique.** Un nouveau rapport cyclique (NRx1) n'agit qu'à l'échantillon suivant ; RavenCore le prenait aussitôt (`channel_1_duty_delay`, `channel_2_duty_delay`).
- **HDMA de la GBC.** Lancé pendant un H-Blank, ou écran éteint, un HBlank DMA copie aussitôt un bloc, puis attend le H-Blank suivant ; écran éteint, il n'en vient pas et le transfert en reste là. Arrêté par l'écriture de $00, FF55 relit $80. RavenCore suivait Pan Docs : écran éteint, le HBlank DMA devenait un transfert général, et l'arrêt relisait les blocs restants. Sur décision du propriétaire, il suit désormais SameSuite (`hdma_mode0`, `hdma_lcd_off`, `gdma_addr_mask`) ; un état gardant un HBlank DMA actif écran éteint, désormais possible, est accepté. Éteindre l'écran pendant un HBlank DMA le termine toujours comme un transfert général, faute de mesure contraire.
- **Son : mise sous tension pendant le front du séquenceur.** Allumé (NR52) pendant que le bit de DIV qui cadence le séquenceur vaut 1, l'APU saute le front qui suit, et ce front ne compte pas pour la longueur : un déclenchement fait alors le cadencement de longueur en plus (`div_write_trigger_10`, `div_trigger_volume_10`, `div_write_trigger_volume_10`).
- **Image : écritures de palette en mode 3.** Un pixel sorti de la FIFO n'est coloré que trois points plus tard : une écriture dans BGP, OBP0, OBP1, la RAM couleur (BCPD, OCPD) ou les bits 0 et 1 de LCDC atteint déjà les pixels sortis pendant les trois points qui la précèdent. RavenCore la faisait voir trois pixels trop tard. Le bus valide désormais ces écritures dès le premier point de leur M-cycle ; les autres bits de LCDC, lus par le fetcher ou qui allument l'écran, gardent leur instant, et la durée du mode 3 ne change pas. Mealybug Tearoom `m3_bgp_change` et `m3_window_timing` (CGB-D) et AGE `m3-bg-bgp` passent. En double vitesse, faute de mesure, l'écriture est validée au premier des deux points du M-cycle.
- **Image : ligne 0 sur GBC.** Sur GBC, l'interruption STAT du mode 2 de la ligne 0 arrive au point 0, comme le compensent les tests Mealybug Tearoom, et non au point 4 comme sur Game Boy (Mooneye `intr_1_2_timing-GS`, vérifié sur DMG et qui échoue sur CGB). La ligne 0 de chaque test Mealybug était décalée de quatre pixels.
- **VRAM au démarrage sans boot ROM.** La boot ROM laisse en VRAM le logo de l'en-tête de la cartouche (tuiles 1 à 24) et le glyphe « ® » (tuile 25), et sur Game Boy la carte BG qui les montre à l'écran ; un jeu qui n'efface pas la VRAM les retrouve. RavenCore la laissait vide. Il y recopie désormais le logo de la cartouche et ces 8 octets de la boot ROM, sur Game Boy et en mode de compatibilité de la GBC, comme le montrent les captures de Mealybug Tearoom ; rien ne change en GBC native, ni avec une vraie boot ROM. Neuf tests Mealybug, qui affichent le « ® » en sprite, se rapprochent de l'attendu (`m3_obp0_change` : de 432 à 112 pixels faux) sans encore passer : leurs autres écarts restent à corriger.
- Tests : redéclenchement d'un canal carré en marche et après un arrêt, rapport cyclique changé au milieu d'un échantillon, front du séquenceur sauté à la mise sous tension, instant de l'interruption mode 2 de la ligne 0 sur Game Boy et sur GBC, pixels qu'atteint une écriture de palette en mode 3, et VRAM laissée sans boot ROM ; chacun échoue sans son correctif. Le test des anciens formats d'état recharge désormais les formats 10 et 11, APU en disposition 1. La ROM synthétique du harnais de conformité éteint le fond, pour garder l'image uniforme que ses tests attendent malgré le logo. Trois tests existants attendaient l'ancien départ des canaux carrés. La CI exécute désormais 256 ROMs de test publiques au lieu de 200 : 47 SameSuite, 3 Mealybug Tearoom et 6 AGE s'ajoutent. Deux tests unitaires du HBlank DMA, qui figeaient le comportement de Pan Docs, suivent désormais SameSuite.
- Performances : le coût est nul en Game Boy et d'environ 1 % d'instructions sur `cgb-acid-hell`, qui écrit la RAM couleur à chaque ligne.

### Reste à faire

- **SameSuite.** Restent l'alignement des canaux sur l'horloge à 1 MHz en double vitesse, les écritures NRx2 pendant qu'un canal joue (« zombie mode »), le balayage du canal 1 et le bruit (canal 4).
- **Mealybug Tearoom.** Restent les écritures de LCDC, SCX, SCY et WX lues par le fetcher, les objets au bord gauche de l'écran (qui décalent la suite de la ligne), et, sur Game Boy, la ligne 0, que contredit Mooneye.

## 0.16.0 - 2026-11-20

La Game Boy Color et la Game Boy ne forment plus qu'**un seul cœur**, **RavenGBC** : comme la console, il lit aussi les jeux Game Boy. Le moteur était déjà commun ; le cœur Libretro RavenGB et l'ancienne façade disparaissent, et le moteur prend le nom de la Game Boy Color. Ce qu'un jeu voit ne change pas, ni le format des états ; l'API C ne change pas. Le cœur Libretro RavenGB, ses clés d'options et l'en-tête C++ `ravenemu/gb/` sont retirés : c'est la raison de la version mineure.

### Modifié

- **Libretro : RavenGBC pour la Game Boy Color et la Game Boy.** `ravenemu_gbc_libretro` ouvre les `.gbc`, `.gb` et `.sgb` ; `ravenemu_gb_libretro` n'existe plus. L'option **Console émulée** (`ravenemu_gbc_hardware`) garde ses valeurs `gbc` (par défaut, comme avant : un jeu Game Boy prend des couleurs) et `gba`, et en gagne trois : `auto` (un jeu Game Boy sur la Game Boy, un jeu Game Boy Color, 0x80 ou 0xC0 en 0x143, sur la GBC), `auto_gba` (de même, la GBC sur une GBA) et `gb` (la Game Boy pour tous, qui refuse un jeu réservé à la GBC, comme RavenGB). La boot ROM lue est celle de la console émulée.
  - Les réglages de RavenGBC enregistrés par RetroArch restent valables. Ceux de RavenGB passent sur RavenGBC : `ravenemu_gbc_palette` (teintes des jeux sur la Game Boy), et les options communes sous `ravenemu_gbc_*` ; les réglages enregistrés sous `ravenemu_gb_*` ne sont pas repris. Pour retrouver RavenGB, choisir **Game Boy** ou **Selon le jeu**.
  - Les sauvegardes de cartouche et le format des états ne changent pas. Comme avant, le moteur refuse un état pris sur une autre console (Game Boy ou Game Boy Color) que celle émulée.
- **Moteur.** `cores/gb` devient `cores/gbc`, et l'ancienne façade `cores/gbc` y est repliée : KEY1 et double vitesse (`src/speed`), port infrarouge (`src/infrared`), tests du matériel CGB (`gbc_color_hardware`). La cible `gb_raven_core` devient `gbc_raven_core`, les en-têtes `ravenemu/gb/` deviennent `ravenemu/gbc/` et le namespace `ravenemu::gb` devient `ravenemu::gbc` ; `gbc_hardware` est retirée. `ravenemu::gbc::make_core(ravenemu::gbc::HardwareModel::cgb)` crée la Game Boy Color, `dmg` la Game Boy, `agb` la GBC d'une GBA, et `automatic` (par défaut) choisit d'après l'en-tête : l'ancien `gbc::make_core()` sans argument, toujours en GBC, demande désormais `HardwareModel::cgb`. Les tests du moteur prennent le préfixe `gbc_`. `RavenCore::ravencore` regroupe `gbc_raven_core` et `gba_raven_core`.
- **API C et façade C++.** Inchangées : `RAVENEMU_GB`, `RAVENEMU_GBC`, `RAVENEMU_GBC_ON_GBA` et `sdk::System` choisissent la console du même moteur. Version mineure : un projet qui consomme le paquet CMake demande `find_package(RavenCore 0.16)`.
- Tests : le test de fumée Libretro joue trois scénarios sur deux cœurs (RavenGBC réglé en Game Boy, RavenGBC tel quel en Game Boy Color, RavenGBA). Nouveau cas : la console choisie pour chaque jeu et chaque valeur de **Console émulée**, jeu réservé à la GBC refusé par la Game Boy ; il échoue si RavenGBC ne suit plus l'option.

## 0.15.4 - 2026-11-14

Cette version apporte des corrections issues d'une relecture du Game Boy, du GBA, de Libretro et de l'API C. Aucune ne change ce qu'un jeu voit : images, son et format des états restent les mêmes. L'API C ne change pas, seul son en-tête est précisé. Elles ferment des écritures hors limites ou des débordements que seuls un état modifié, une ROM hostile ou un partenaire réseau anormal pouvaient atteindre.

### Corrigé

- **Game Boy, état modifié.** Un état gardant le PPU en mode 3 au bout de la ligne (`transfer_x` à 160) était accepté ; le pixel suivant s'écrivait hors de la ligne, et hors de l'image à la ligne 143. Le mode 3 passe en H-Blank dès son 160e pixel : un tel état est désormais refusé.
- **GBA, Huffman sans fin (SWI 0x13).** Un arbre en chaîne lu dans une ROM lente pouvait compter plus de deux milliards de cycles dans un seul appel : débordement du compteur d'attente du bus, plusieurs secondes de blocage et un état pris ensuite impossible à recharger. L'appel s'arrête désormais à 2^27 cycles (huit secondes de console), signalé aux diagnostics et sans rien écrire ; aucun jeu n'en approche.
- **GBA, ObjAffineSet (SWI 0x0F).** Les multiples de l'écart r3 étaient calculés en entier signé : débordement pour un écart de 2^30 ou plus. Ils le sont désormais modulo 2^32, comme les adresses.
- **GBA, câble distant.** La durée d'un transfert reçue du partenaire n'était pas bornée : une valeur hors de toute durée réelle débordait au départ du transfert et rendait l'état pris en attendant impossible à recharger. Elle est bornée comme dans un état.
- **GBA, état DMA.** Un état donnant à une phase de DMA jusqu'à 2^31 cycles figeait le CPU deux minutes ; une phase dure au plus un accès (36 cycles), et l'état est refusé au-delà de 64.
- **GBA, ROM refusée.** Le nouveau jeu n'est installé qu'une fois entier, empreinte comprise : un refus laisse l'ancien en place.
- **Libretro.** `retro_serialize` ne peut plus sortir du tampon si un joueur du câble link dépasse la marge de l'état (soustraction non signée). `retro_unserialize` et `retro_set_environment` ne laissent plus passer une erreur d'allocation par l'ABI C, et les messages d'erreur des fonctions `retro_*` sont écrits au journal sans demander de mémoire : un manque de mémoire ne peut plus relancer une exception en sortant. Un redémarrage interrompu (`retro_reset`) est écrit au journal.
- **API C.** Un `ravenemu_load` refusé laisse la partie en cours accessible, batterie non sauvegardée comprise, au lieu de la rendre injoignable. L'en-tête précise la limite de 0x58000 octets de `ravenemu_read_achievement_memory`, le moment où prendre `ravenemu_state_size` avant `ravenemu_save_state`, et l'arrêt des appels réseau avant `ravenemu_remote_link_destroy`.
- Nouveaux tests : état PPU au bout de la ligne, Huffman sans fin, ObjAffineSet avec un écart de 2^30 et 2^31, durée distante hors bornes, phase DMA de 2^31 cycles, et états Libretro abîmés (tronqués, mauvais en-tête, longueur au-delà de la fin, tampon trop petit) refusés sans toucher au jeu en cours. Chaque test des cœurs échoue sans son correctif (ObjAffineSet sous UBSan) ; les états Libretro abîmés étaient déjà refusés, ce test le garde.

## 0.15.3 - 2026-11-07

Cette version supprime les parasites du son des jeux Game Boy Color. L'API, Libretro, le Game Boy, le GBA et le format des états ne changent pas.

### Corrigé

- **Son GBC sans parasites.** En mode CGB, et en GBC sur GBA, le condensateur de sortie de l'APU prenait le facteur MGB/CGB de Pan Docs, 0,998943 par point : une constante de temps de 0,23 ms, une coupure vers 700 Hz. Il ne retirait plus seulement la composante continue, mais les graves et la forme des notes : chaque front de créneau sortait en impulsion retombée en moins d'une milliseconde, et une basse devenait un train de claquements. La CGB prend désormais le facteur du DMG, 0,999958 par point (5,7 ms, coupure vers 28 Hz) : le condensateur qui retire lentement le continu, tel que Pan Docs le décrit. Sur des homebrews GBC joués une minute, la part de l'énergie sous 300 Hz remonte de 15 à 59 % (Aevilia), de 25 à 60 % (A Walk in Snow) et de 22 à 42 % (K32 Super Rocket), et les pics qui dominaient le signal s'atténuent. Seuls les échantillons sonores en mode CGB changent ; le mode DMG et le format des états restent les mêmes.
  - Nouveau test `cgb_keeps_a_square_waves_shape_test` : un carré à 64 Hz garde, 2 ms après un front, plus de 60 % de son niveau, sur DMG comme sur CGB. Il échoue avec l'ancien facteur.
  - Écartés par mesure : l'APU différé de la 0.15.1 (le son de cinq homebrews GBC est identique au bit près entre la 0.15.0 et la 0.15.2) et le coût du cœur (une image GBC coûte moins qu'une image GBA).

## 0.15.2 - 2026-11-07

Cette version rend le cœur Game Boy Advance plus rapide, sans rien changer à ce qu'il émule : images, son et états restent identiques au bit près. Avec le compilateur de l'application Android, un jeu demande de 1,2 à 1,5 fois moins de calcul par image. L'API, Libretro, le Game Boy et le format des états ne changent pas.

### Modifié

- **Cœur GBA plus rapide**, sans rien changer à ce qu'il émule : images, son et état final restent identiques au bit près à ceux de la 0.15.1 sur les suites de test publiques (jsmolka, FuzzARM, suite mGBA) et sur quatre jeux du commerce testés en local (Pokémon Émeraude et Rubis, The Legend of Zelda, Grand Theft Auto), en jouant de 1 200 à 3 000 images avec des appuis de touches, en traçant une image sur deux et en rechargeant un état en route. Le format des états ne change pas. Instructions exécutées par image : de 1,21 à 1,54 fois moins avec Clang en -O2, le compilateur de l'application Android (Pokémon Émeraude 33,2 → 23,7 millions, GTA 10,2 → 6,6) ; de 1,05 à 1,45 fois moins en -O3, l'option des cœurs Libretro publiés.
  - **Affichage.** La palette convertie en couleurs est relue au début de chaque ligne tracée, au lieu d'une conversion par pixel ; une comparaison à la copie de la dernière conversion voit tout changement, CPU, DMA, codes de triche ou état chargé. Un plan texte sans mosaïque se trace tuile par tuile : chaque ligne de tuile se décode une fois, et une ligne transparente est sautée. Les bornes des fenêtres et les coefficients de BLDALPHA et BLDY se lisent une fois par ligne. Sans effet de couleur, seule la couche du dessus est tenue à jour.
  - **Processeur.** La lecture d'instruction est spécialisée en Thumb et en ARM, et le tampon de préchargement de la cartouche garde l'adresse de l'instruction qu'il attend au lieu de la recalculer. Les formats Thumb rares (PUSH/POP, LDMIA/STMIA, SWI, drapeau C de MUL) sont sortis de la fonction principale : ils imposaient à chaque instruction Thumb une grande pile et le contrôle de pile du compilateur. La ligne d'IRQ suit les changements de IE, IF et IME au moment où ils se font, au lieu d'être recalculée à chaque instruction ; elle l'est encore une fois après un chargement d'état.
  - Nouveaux tests : couleur changée en cours d'image, plan texte 4 bpp (miroir, banque de palette, ligne vide, défilement), tuile 8 bpp hors de la VRAM, fenêtre passant par le bord de l'écran, BLDY, et tampon de préchargement restauré par un état.

### Corrigé

- **Test `gba_raven_core`** : la vérification de l'horloge réelle du RTC échouait environ une fois sur 200. Le cœur lit l'heure avec `std::chrono::system_clock`, le test la lisait avec `std::time()`, qui suit sous Linux une horloge grossière en retard de quelques millisecondes ; à un changement de seconde, le RTC paraissait en avance. Le test lit désormais la même horloge que le cœur.

## 0.15.1 - 2026-11-07

Cette version rend le cœur Game Boy et Game Boy Color environ 1,7 fois plus rapide, sans rien changer à ce qu'il émule : images, son et états restent identiques au bit près. L'API, Libretro, le GBA et le format des états ne changent pas.

### Modifié

- **Cœur GB/GBC environ 1,7 fois plus rapide**, sans rien changer à ce qu'il émule : sur 1 339 ROM de test publiques, 120 images chacune, en DMG comme en CGB, les images, le son et l'état final restent identiques au bit près. Seule exception, attendue : l'état des trois ROM MBC3 à horloge, qui contient l'heure réelle et change déjà d'un lancement à l'autre. Le format des états ne change pas. Mesuré en instructions exécutées par image, une mesure stable : de 23,7-25,4 millions à 14,5-14,7 millions, sur une boucle vide, `cpu_instrs`, `dmg_sound` et `cgb-acid-hell`.
  - **APU différé.** Le bus l'avançait d'un point à chaque point d'image, soit 70 224 fois par image, et y faisait avancer les quatre canaux : le quart du temps du cœur. Entre deux accès, l'APU ne dépend que du temps écoulé, et avancer de N points d'un coup donne le même état que N pas d'un point. `tick()` entasse donc le temps et `catch_up()` le rattrape avant tout ce qui l'observe ou le modifie : registres, wave RAM, PCM, échantillons, séquenceur, états et réinitialisations. Au-delà de 65 536 points en attente, l'APU rattrape de lui-même, pour qu'un jeu qui bloque le séquenceur n'entasse pas le temps sans fin.
  - **Raccourcis exacts du bus**, quand le composant n'a rien à faire : timer éteint sans recharge en attente, port série sans transfert, DMA OAM et HDMA inactives, cartouche sans horloge propre (toutes sauf HuC3 et MBC7).
  - **PPU** : des points 81 à 447 d'une ligne, aucune règle de point particulier ne s'applique. En HBlank et en VBlank, le point se réduit alors à avancer le compteur, et en mode 3 le reste de la fonction est sauté.
  - Nouveau test `deferred_ticks_match_single_dots_test` : un APU avancé par paquets irréguliers rend exactement les registres, la wave RAM, le PCM, les échantillons et l'état d'un APU avancé point par point, sur DMG comme sur CGB.

## 0.15.0 - 2026-11-06

Cette version lit les codes de triche comme l'appareil et comme RetroArch : les codes GameShark et Action Replay déjà déchiffrés, les codes Codebreaker tels que la console les exécute et le Game Genie par groupes passent, dans RetroArch comme dans l'API C. Elle corrige aussi le câble distant, plusieurs fonctions du BIOS et l'EEPROM des grandes ROM GBA, ainsi que le joypad Game Boy. Le format des états ne change pas.

### Ajouté

- **Codes de triche, comme dans RetroArch.** Sur la base de triches de RetroArch (`libretro-database`), 229 codes GBA et 115 codes Game Boy et GBC refusés jusqu’ici passent : 6 530 codes GBA sur 7 009 et 24 675 codes Game Boy et GBC sur 26 124. Les codes encore refusés sont des modèles à compléter (`01??E4CB`), des codes Xploder, des codes Codebreaker chiffrés, des patchs de ROM ou des codes faux.
  - GBA : les codes GameShark v1/v2 et Action Replay v3 **déjà déchiffrés** (« RAW ») sont reconnus. Ils sont essayés après les deux chiffrements, avec les mêmes règles de validité, et aucun code de la base n'y change de sens.
  - GBA, Codebreaker : un code s'exécute comme sur l'appareil. Un miroir de l'EWRAM, de l'IWRAM, de la palette ou de l'OAM vise la mémoire qu'il répète. Une écriture de 16 bits ignore le bit 0 de l'adresse. Une écriture de 8 bits (type 3) ne garde que l'octet bas. Les lignes d'identification (type 0) et d'accroche (type 1) ne sont pas vérifiées, et le remplissage d'une chaîne d'octets (type 5) est ignoré.
  - Game Boy : un Game Genie écrit par groupes de trois chiffres séparés comme des lignes (`ABC+DEF+GHI`) est lu comme `ABC-DEF-GHI`.

### Corrigé

- **Câble distant** : la file des messages reçus est bornée à 4 096. Un partenaire qui envoie plus que la console ne lit, par exemple pendant une pause de l'émulation, ne remplit plus la mémoire : il n'est plus servi, `ravenemu_remote_link_receive()` renvoie 0 et l'état passe à `RAVENEMU_REMOTE_INCOMPATIBLE` jusqu'au prochain branchement. Un transfert en attente finit comme sans câble.
- **GBA, MidiKey2Freq** : une touche hors de la plage MIDI ne convertit plus une valeur infinie ou NaN en entier (comportement indéfini, relevé par UBSan). Le résultat est borné à 0-0xFFFFFFFF.
- **GBA, CpuFastSet** : la copie et le remplissage se font par blocs de huit mots, le compte arrondi au multiple de 8 supérieur, comme le BIOS (GBATEK). Un compte de 1 copiait un seul mot.
- **GBA, EEPROM et ROM de 32 Mio** : au-delà de 16 Mio de ROM, seuls les 256 derniers octets de 0x0D000000-0x0DFFFFFF vont à l'EEPROM (GBATEK) ; le reste lit la ROM, au lieu de bits d'EEPROM.
- **Game Boy, interruption joypad** : sélectionner dans P1 une rangée où une touche est déjà tenue abaisse sa ligne et demande l'interruption, comme un appui (Pan Docs). Un appui dont la ligne était déjà basse, par l'autre rangée, n'en demande plus.
- **Game Boy, STOP** : seul un appui pendant l'arrêt le termine. Un appui antérieur, déjà relâché, réveillait la console aussitôt.
- **Publication** : lancée à la main avec un tag qui existe déjà, elle compile et publie le commit de ce tag, et non la tête de la branche choisie. Un seul commit est résolu pour toute la publication.

## 0.14.0 - 2026-10-24

Cette version ouvre à l'API C les codes de triche et la Game Boy Color d'une Game Boy Advance : RavenEmu Android et RavenEmu PC peuvent désormais les proposer. Les jeux Game Boy sur une GBC sans boot ROM prennent les couleurs que sa boot ROM leur choisit, jeu par jeu, au lieu de gris. Le BIOS d'une GBA peut remplacer celui de RavenCore. Dans RetroArch, les cartouches à capteur suivent les capteurs du téléphone, et deux joueurs peuvent se relier par câble link. Le format des états GBA passe à 17.

### Ajouté

- **Codes de triche dans l'API C.**
  - `ravenemu_check_cheat()` vérifie un code sans handle, au moment où le joueur le saisit, et laisse la raison d'un refus, en français, dans `ravenemu_last_error()`.
  - `ravenemu_set_cheats()` active une liste de codes à partir de l'image suivante. Si une entrée est refusée, la liste précédente reste active et l'erreur nomme l'entrée, par exemple « code de triche 2 : … ».
  - Formats, survie aux chargements, réinitialisations et états : comme dans RetroArch depuis la 0.12.0.
- **`RAVENEMU_GBC_ON_GBA`** pour `ravenemu_create()`, et `sdk::System::game_boy_color_on_gba` dans le SDK C++ : la GBC d'une Game Boy Advance, `gb::HardwareModel::agb` depuis la 0.13.0.
- **Couleurs des jeux Game Boy sur une GBC.**
  - `Core::set_gbc_compatibility_colors()` et `ravenemu_set_gbc_colors()` choisissent entre les couleurs de la boot ROM, quatre gris et les douze combinaisons de touches tenues pendant son logo : Haut (brun), A + Haut (rouge), B + Haut (sépia), Gauche (bleu), A + Gauche (bleu-violet), B + Gauche (gris), Bas (pastel), A + Bas (jaune et rouge), B + Bas (jaune et brun), Droite (vert et rouge), A + Droite (vert et bleu), B + Droite (négatif).
  - Dans RavenGBC, l'option **Couleurs des jeux Game Boy** fait de même.
  - Le réglage s'applique tout de suite, et survit au chargement, au reset et aux états.
  - Les gris sont ceux de B + Gauche.
  - Une boot ROM fournie choisit elle-même ses couleurs.
- **Gris neutre** pour la palette de RavenGB.
- **Vrai BIOS GBA, facultatif.** RavenCore répond toujours lui-même aux appels du BIOS par défaut ; le BIOS d'une console (16 Kio) peut désormais le remplacer.
  - Les SWI et les IRQ du jeu passent alors par lui. Il joue son animation de démarrage, sauf si on la saute : le jeu démarre alors comme avec le BIOS de RavenCore.
  - `Core::set_gba_bios()` et `ravenemu_set_gba_bios()` le donnent, ou reviennent au BIOS de RavenCore, à partir du prochain chargement ou reset.
  - Dans RavenGBA, l'option **BIOS** (catégorie Système) lit `gba_bios.bin` dans le dossier système de RetroArch : « BIOS de RavenCore » par défaut, « Vrai BIOS, avec son animation » ou « Vrai BIOS, sans animation ». S'il manque, un message le dit et le jeu démarre avec le BIOS de RavenCore. Le fichier d'informations le déclare comme micrologiciel facultatif.
  - Un état ne se recharge qu'avec le BIOS qui l'a créé. Sinon, le refus le dit : « État pris avec un vrai BIOS GBA, absent ici », « … avec le BIOS de RavenCore, pas avec un vrai BIOS » ou « … avec un autre BIOS GBA ». Recharger un état garde le BIOS en place.
  - Aucun BIOS n'est fourni.
- **Capteurs du téléphone ou de la manette dans RetroArch.** Les cœurs Libretro lisent ceux de l'appareil par l'interface de capteurs de Libretro, avec les conversions de RavenEmu Android :
  - l'accéléromètre incline Kirby Tilt 'n' Tumble et Command Master (MBC7), Yoshi Topsy-Turvy et Koro Koro Puzzle. À plat, l'appareil n'est pas incliné ;
  - le gyroscope fait tourner WarioWare: Twisted! : un demi-tour par seconde donne la pleine échelle ;
  - le capteur de lumière éclaire Boktai si l'option **Lumière du capteur solaire** vaut « Capteur de lumière de l'appareil ». Rien sous 1000 lux, le plein soleil vers 100 000 lux. Sans capteur, un message le dit et le soleil reste à 50 %.
  - Le stick gauche s'ajoute aux capteurs. Un capteur ne s'allume que pour un jeu qui en a besoin, et s'éteint avec lui. L'option **Capteurs de l'appareil** (catégorie Commandes) les ignore.
  - L'accélération en m/s² de certains frontends anciens est reconnue à sa norme, et ramenée en g.
- **Deux joueurs reliés par câble link dans RetroArch.** Les trois cœurs déclarent le sous-système « Deux joueurs (câble link) » (`link`). Il charge deux jeux de la même console et les relie par le câble local de RavenCore :
  - les deux écrans côte à côte, le joueur 1 à gauche ;
  - une manette par joueur, ports 1 et 2 ;
  - une sauvegarde par joueur, que RetroArch nomme d'après la ROM de chacun : celle d'une partie en solo sert telle quelle ;
  - le son du joueur 1 ;
  - les états, le reset et le mélange d'images pour les deux consoles. L'état d'une paire ne se recharge pas dans un jeu seul, ni l'inverse. Si la console du joueur 2 refuse le sien, le joueur 1 reprend le sien.
  - RetroAchievements, les codes de triche et les capteurs de l'appareil restent au joueur 1. Sur GBA, il est la console parente.
  - Un jeu refusé nomme son joueur : « joueur 2 : … ».

### Modifié

- **Jeu Game Boy sur une GBC sans boot ROM : en couleurs.** Il prend les palettes que la boot ROM de la GBC lui aurait choisies, au lieu de quatre gris (Pan Docs, « Compatibility palettes ») :
  - Pour un jeu Nintendo, d'après la somme des octets de son titre, départagée par sa 4e lettre quand il le faut : Pokémon Rouge en rouge, Bleu en bleu, Pikachu en jaune et rouge, Link's Awakening, Metroid II, Kirby… La table vient de [The Cutting Room Floor](https://tcrf.net/Notes:Game_Boy_Color_Bootstrap_ROM) (CC BY 3.0, voir `NOTICE.md`) : 94 sommes de titre, 51 triplets de palettes.
  - Pour un jeu inconnu ou d'un autre éditeur, ses couleurs par défaut. Ce sont celles des captures de référence des suites publiques.
  - Le B qu'elle laisse au jeu (la somme du titre) et le choix des palettes partagent désormais le même calcul.
  - L'option **Gris** rend l'ancien rendu.
  - `gb_conformance_runner --compatibility-palette boot-default` reste accepté, mais n'est plus nécessaire.

### Compatibilité des états instantanés

- **GBA : format 17.** L'état se termine par le BIOS utilisé : celui de RavenCore, ou l'empreinte SHA-256 du vrai. Les états aux formats 11 à 16 se rechargent, avec le BIOS de RavenCore. Un état au format 17 ne se recharge pas dans une version 0.13.x.
- **GB/GBC : format 11**, inchangé.
- **API C : version 0**, avec des ajouts seulement : une valeur de `ravenemu_system`, l'énumération `ravenemu_gbc_colors` (automatique, gris et douze combinaisons de touches) et quatre fonctions. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.14)`.
- **API C++** : `Core` gagne `set_gbc_compatibility_colors()` et `set_gba_bios()`, avec une implémentation par défaut, et `GbcCompatibilityColors`.

### Tests

- `ravenemu_c_api` :
  - codes vérifiés sans handle : acceptés, ou refusés avec leur raison, pour une autre console, un système inconnu ou un code absent ;
  - deux codes GameShark appliqués dès l'image suivante ;
  - une liste dont la deuxième entrée est refusée : l'erreur la nomme, et l'ancienne liste reste active ;
  - avec `RAVENEMU_GBC_ON_GBA`, B vaut 1 au démarrage d'un jeu GBC ; avec `RAVENEMU_GBC`, il vaut 0 ;
  - les couleurs d'un jeu Game Boy, puis des gris, puis le négatif de B + Droite ; le réglage est refusé sur un handle GB ou GBA, ou pour une valeur hors de l'énumération.
  - un BIOS fait maison qui marque l'IWRAM à la mise sous tension : pris au reset suivant seulement, sauté sur demande, refusé avec une autre taille ou sur un handle GB ; son état est refusé par un handle sans lui.
- `gba_raven_core`, avec un BIOS fait maison qui marque l'IWRAM au démarrage et à chaque SWI :
  - le démarrage et le SWI passent par lui, sauf le démarrage quand on saute l'animation ;
  - un état repris continue au même cycle ; il est refusé sans ce BIOS, avec un autre, et un état du BIOS de RavenCore l'est avec lui ;
  - un nouveau réglage attend le prochain chargement, un état rechargé d'ici là garde le BIOS en place ;
  - une image de 16383 octets est refusée, et un cœur Game Boy refuse tout BIOS GBA.
- `libretro_smoke_gba` : l'option BIOS déclarée, avec sa catégorie et sa valeur par défaut ; `gba_bios.bin` lu dans le dossier système, avec ou sans animation, ignoré par défaut, et son absence signalée.
- `libretro_smoke_*`, avec un frontend qui simule les capteurs d'un téléphone :
  - un jeu MBC7 lit 81D0h - 38h et 81D0h + 1Ch pour un appareil penché de 0,5 g à droite et de 0,25 g vers le joueur, en g comme en m/s². Il lit le repos quand l'option écarte les capteurs, et l'accéléromètre se rallume quand on la rétablit en jeu ;
  - sur GBA, Yoshi Topsy-Turvy lit 392h + 70h et 3A0h - 38h dans son capteur. WarioWare: Twisted! lit 6C0h + 191h pour un quart de tour par seconde dans le sens horaire ;
  - le capteur de lumière ne s'allume pour Boktai que si l'option le demande, et son absence est signalée ;
  - chaque capteur s'éteint avec le jeu.
- `libretro_smoke_*`, deux joueurs reliés :
  - le sous-système est déclaré, avec une sauvegarde par joueur ;
  - l'image fait deux largeurs et les deux manettes sont lues ;
  - le joueur 1 reçoit par le port série le mot du joueur 2 : 99h sur Game Boy (horloge interne contre externe), 5678h sur GBA en mode multijoueur. Sans câble, il lirait FFh ;
  - la sauvegarde du joueur 2 est exposée, et un état de la paire se recharge à l'identique ;
  - un état de jeu seul est refusé, comme un sous-système inconnu ou un seul jeu.
- En local, Pokémon Émeraude et Rubis chargés ensemble par le sous-système, chacun avec sa sauvegarde, s'affichent côte à côte. Rubis reprend sa partie jusqu'au Club Link.
- En local, avec un BIOS libre (Cult-of-GBA, licence MIT, ni fourni ni téléchargé par le projet) : les ROMs de test jsmolka (ARM, Thumb, mémoire, sauvegardes, NES, unsafe) et FuzzARM passent, avec et sans animation. Seule jsmolka bios échoue : elle vérifie des mots du BIOS officiel, absents de ce BIOS libre. Pokémon Émeraude et Zelda tournent comme avec le BIOS de RavenCore, à la même vitesse.
- `gb_raven_core` : un jeu Game Boy sur GBC dessine la couleur `$1BEF` de la boot ROM. En gris, ses trois composantes sont égales. Après un état ou un reset, il suit le réglage du moment.
- `gb_raven_core`, couleurs par jeu : un titre de somme 14h (Pokémon Rouge) dessine le rouge `$421F`, avec l'éditeur 01h comme avec 33h et « 01 ». La somme 61h dessine le bleu `$7E8C` avec la 4e lettre E (Pokémon Bleu), et les couleurs par défaut avec une autre lettre. Un autre éditeur garde aussi les couleurs par défaut. B + Droite donne le négatif, et « Gris » les gris de B + Gauche. Le test échoue quand on ignore la 4e lettre ou l'éditeur (vérifié).
- Les tables se vérifient à la compilation : chaque titre et chaque combinaison renvoie à un triplet, aucun titre n'est ambigu, et le triplet par défaut est celui des captures de référence.
- Les 200 tests publics GB/GBC passent toujours, captures de référence en mode de compatibilité comprises.

## 0.13.0 - 2026-10-23

Cette version comble une partie des écarts relevés face aux émulateurs de référence (mGBA, SameBoy, Gambatte, VBA-M, gpSP). Elle prend en charge le MBC30 et le mode Game Boy Advance des jeux GBC. Les cœurs Libretro gagnent le mélange d'images, le blocage des directions opposées et les boot ROMs du dossier système. L'API C et le format des états ne changent pas ; l'API C++ gagne un modèle de console.

### Ajouté

- **MBC30** (Pan Docs), la variante du MBC3 de *Pocket Monsters Crystal Version* au Japon : 8 bits de banque de ROM (4 Mio) et 8 banques de RAM (64 Kio). Elle est reconnue à 64 Kio de RAM ou à plus de 2 Mio de ROM.
- **Mode Game Boy Advance des jeux GBC.**
  - `gb::HardwareModel::agb` émule la GBC d'une Game Boy Advance. Elle démarre avec B = 1, ou B + 1 pour un jeu Game Boy, avec les drapeaux de ce `INC B` (Pan Docs, « Power Up Sequence »).
  - Le diviseur prend un cycle machine d'avance : celui de cette instruction en plus.
  - Les jeux qui testent ce registre débloquent leurs bonus GBA, comme Zelda Oracle ou Shantae.
  - Dans RavenGBC, l'option **Console émulée** le choisit, au chargement du jeu.
- **Mélange d'images** dans les trois cœurs Libretro. Il atténue le scintillement des jeux qui affichent un objet une image sur deux.
  - **Mélange** : la moyenne des deux dernières images.
  - **Rémanence** : 3/8 de l'image affichée restent, comme sur un écran LCD lent.
  - Le mélange s'applique après la palette et la correction des couleurs, et change pendant le jeu.
- **Directions opposées.** Haut et bas, ou gauche et droite, tenus ensemble sont bloqués par défaut, comme sur la croix de la console : certains jeux plantent sinon. L'option **Directions opposées** les autorise.
- **Boot ROMs du dossier système** pour RavenGB et RavenGBC.
  - Fichiers reconnus : `dmg_boot.bin` ou `gb_bios.bin`, `cgb_boot.bin` ou `gbc_bios.bin`, `agb_boot.bin` pour le mode Game Boy Advance.
  - Un fichier d'une autre taille est ignoré, et le journal le dit.
  - L'option **Boot ROM** les écarte. Les fichiers `.info` les déclarent comme firmwares facultatifs.
- Les options Libretro se rangent en quatre catégories : **Image**, **Commandes**, **Système** et **Cartouche**.

### Modifié

- **États et boot ROM.** Un état pris après la boot ROM se recharge désormais avec ou sans elle : seul un état pris pendant qu'elle s'exécute exige la même. Avant, ajouter ou retirer une boot ROM rendait inutilisables tous les états d'un jeu Game Boy. C'est utile maintenant que RavenGB et RavenGBC prennent celle du dossier système, où beaucoup de joueurs en ont déjà une pour d'autres cœurs.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés. Un état MBC30 accepte désormais une banque de ROM au-delà de 0x7F.
- **API C : version 0**, inchangée. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.13)`.
- **API C++** : `gb::HardwareModel` gagne `agb`. Un `switch` exhaustif sur ce type doit traiter la nouvelle valeur.

### Tests

- Tests publics GB/GBC : 200 au lieu de 198. Les tests Mooneye `misc/boot_regs-A` et `misc/boot_div-A` passent en mode `agb`. Ils échouent en mode `cgb`, comme `boot_regs-cgb` et `boot_div-cgbABCDE` échouent en mode `agb`. `gb_conformance_runner` et le manifeste acceptent `--hardware agb`.
- `gb_cartridge_mbc` : banques de ROM et de RAM du MBC30, face à un MBC3 ordinaire, et banque de ROM au-delà de 0x7F gardée dans un état.
- `gb_raven_core` :
  - registres de démarrage d'une GBC et d'une GBA, pour un jeu GBC et pour un jeu Game Boy ;
  - avec une boot ROM maison : un état pris après elle se recharge sans elle ou avec une autre ; un état pris pendant qu'elle s'exécute est refusé dans ces deux cas.
- `libretro_smoke_gb`, `_gbc` et `_gba`, avec un jeu maison qui change de fond à chaque image et range la croix en mémoire :
  - gauche et droite bloquées, puis autorisées ;
  - le mélange et la rémanence, comparés au calcul attendu ;
  - sur RavenGBC, B vaut 1 en mode Game Boy Advance ;
  - une boot ROM du dossier système exécutée, puis écartée par l'option ;
  - les nouvelles options v2 et leurs catégories.

## 0.12.0 - 2026-10-23

Cette version complète les cœurs Libretro. Ils sont désormais publiés pour Windows, macOS et Android, prennent les codes de triche, gagnent des options d'image et signalent un jeu refusé. Le cœur ne dessine plus les images que RetroArch n'affiche pas. L'API C et le format des états ne changent pas ; l'API C++ gagne les codes de triche.

### Ajouté

- **Cœurs Libretro pour toutes les plateformes.** Chaque version publie, en plus de Linux x86-64 :
  - Windows x86-64, avec le runtime C++ intégré : pas de redistribuable Visual C++ à installer ;
  - macOS 11 ou plus récent, en une bibliothèque universelle pour Apple Silicon et Intel ;
  - Android arm64-v8a et armeabi-v7a, nommés `*_libretro_android.so` comme l'attend RetroArch pour Android.
  - La CI fournit les mêmes archives à chaque PR. `libretro/package.sh` les assemble : `cores/` et `info/`.
- **Options d'image.**
  - Palette des jeux Game Boy : vert (Game Boy) ou gris (Game Boy Pocket).
  - Correction des couleurs LCD pour la Game Boy Color et la Game Boy Advance, la même que RavenEmu Android : environ 28 % de désaturation, puis un gamma de 1,15.
  - Elles changent pendant le jeu.
- **Options v2.** Libellés et descriptions en français, catégories **Image** et **Cartouche**. Un frontend plus ancien garde la liste simple.
- **Codes de triche**, dans le menu de RetroArch et par l'API C++.
  - **Game Boy et Game Boy Color.**
    - Game Genie : l'octet est remplacé à la lecture de la ROM, comme le fait l'adaptateur ; sa comparaison écarte les autres banques.
    - GameShark : l'octet est récrit à chaque image, dans la banque de RAM de cartouche choisie par le code, ou de WRAM de la GBC pour 91 à 97.
  - **GBA.** Codebreaker non chiffré, GameShark v1/v2 et Pro Action Replay v3 chiffrés ; ces deux derniers sont reconnus à leur déchiffrement.
    - Pris en charge : écritures, additions, opérations logiques, séries, écritures par pointeur, conditions (dont les blocs IF/ELSE/ENDIF de l'Action Replay) et test des touches du Codebreaker.
    - Les codes s'exécutent une fois par image, hors du temps de la console : ils ne décalent pas son minutage d'un cycle.
  - **Non pris en charge**, avec un message qui le dit : patchs de ROM GBA, changement de chiffrement `DEADFACE`, Codebreaker chiffré (type 9). Les codes des boutons des appareils n'ont pas d'effet, faute de bouton.
  - Un code refusé affiche sa raison à l'écran et dans le journal, par exemple « RavenGB : code de triche 1 refusé (le code GameShark « 01021234 » vise la ROM : c'est le rôle d'un code Game Genie) ».
  - **API C++.** `parse_cheat` décode une entrée et lève `CheatError` avec la raison d'un refus ; `Core::set_cheats` active la liste. Les codes survivent aux changements de ROM, aux réinitialisations et aux états, sans y être enregistrés.
- **Messages.** Un jeu refusé affiche sa raison à l'écran et dans le journal de RetroArch, par exemple « RavenGBA : jeu refusé (ROM GBA trop courte) ». Une erreur pendant le jeu, une fois par partie, et un état refusé vont au journal.

### Modifié

- **Images et son que RetroArch n'utilise pas** (anticipation « run-ahead », avance rapide), signalés par `RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE` :
  - le cœur GBA ne dessine pas l'image ;
  - aucun cœur ne la convertit, et RetroArch reprend l'image précédente ;
  - le son de ces images est jeté.
  - Sans reprise de l'image possible (`RETRO_ENVIRONMENT_GET_CAN_DUPE`), l'image est dessinée comme avant.
- Les options GBA existantes gardent leurs clés et leurs valeurs ; seuls leurs libellés passent en français.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés.
- **API C : version 0**, inchangée. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.12)`.
- **API C++** : `Core::set_cheats` est une méthode virtuelle nouvelle, avec une implémentation par défaut.

### Tests

- `libretro_smoke_gb`, `_gbc` et `_gba` vérifient désormais :
  - une image et un son non voulus : l'image précédente est reprise, aucun son ne part ;
  - un jeu refusé : sa raison est au journal et à l'écran ;
  - la palette Pocket appliquée en cours de jeu ;
  - la correction LCD sur un fond rouge pur : `0xBF0909`, la valeur que donne la formule de RavenEmu Android ;
  - les options v2 : libellés, catégories et valeurs par défaut ;
  - un code de triche refusé, signalé avec sa raison, et un code accepté, appliqué dès l'image suivante.
- `ravenemu_cheats`, nouveau :
  - le chiffrement contre le vecteur de référence de l'algorithme (clé et bloc nuls), et l'aller-retour avec les graines GameShark et Action Replay ;
  - le décodage de chaque format, dont l'exemple GameShark de Pan Docs ;
  - les conditions, les blocs IF/ELSE/ENDIF, les séries et les pointeurs, exécutés sur une mémoire factice ;
  - les refus, chacun avec sa raison.
- `gb_raven_core` : un code Game Genie appliqué ou écarté par sa comparaison, un code GameShark en WRAM, en banque de WRAM GBC et en banque de RAM de cartouche, et des codes conservés à la réinitialisation.
- `gba_raven_core` :
  - des codes qui ne font que lire laissent l'état identique, octet pour octet, à celui d'une console sans codes ;
  - des écritures appliquées, conservées après un état, retirées avec la liste.

## 0.11.0 - 2026-10-23

Cette version corrige le câble link distant GBA quand le réseau ajoute de la latence : un échange Pokémon entre un téléphone et un PC finissait en « Erreur de communication » dès la salle d'échange. Le protocole reste en version 2 et se relie à la 0.10.0. L'API C ne change pas ; l'API C++ gagne une méthode.

### Corrigé

- **Câble link distant GBA : l'enfant prenait des images d'avance.** Le parent attend un aller-retour réseau par transfert. Pokémon en enchaîne neuf par image : à 20 ms d'aller-retour, le parent tombait vers 5 images par seconde, pendant que l'enfant restait à 60. L'enfant prenait ainsi des centaines d'images d'avance, et le jeu finissait par couper la liaison.
  - L'enfant suit désormais l'horloge du parent grâce aux écarts annoncés à chaque transfert. Tant que les transferts se suivent à moins de deux images d'écart, il ne la devance pas de plus de trois images : il attend le transfert suivant, une seconde au plus. Si le parent se tait au-delà, ou quitte le mode multijoueur, l'enfant reprend sa route ; l'avance prise hors liaison ne compte pas.
  - Mesuré sur un échange Pokémon Rubis ↔ Émeraude complet, avec la latence dès l'arrivée au Centre Pokémon et deux consoles tenues à 60 images par seconde :

    | Aller-retour | 0.10.0 | 0.11.0 |
    |---|---|---|
    | 0 ms | échange complet, 60 images par seconde | échange complet, 60 images par seconde |
    | 6 ms | non mesuré ainsi | échange complet, les deux consoles vers 16 images par seconde pendant la liaison |
    | 20 ms | « Erreur de communication » dans la salle d'échange | échange complet, les deux consoles vers 5 images par seconde pendant la liaison |

### Modifié

- **Écart des transferts GBA.** Une GBA envoie l'écart réel depuis son transfert précédent ; la 0.10.0 le plafonnait à 125 829 cycles. Une console en 0.10.0 le plafonne toujours à la réception : rien ne change pour elle. Face à un partenaire en 0.10.0, reconnu à un écart d'exactement 125 829 cycles, une console en 0.11.0 ne règle pas son pas sur lui.
- `RemoteLink::wait_until` attend un message sans le prendre, jusqu'à une échéance.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés.
- **API C : version 0**, inchangée. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.11)`.

### Tests

- `ravenemu_remote_link` : pas du parent en GBA, comme dans les salles du Club Câble. Le parent fait 12 images de 9 transferts chacune, à 0 et 5 ms de latence, et l'enfant tourne comme dans une application. Entre le premier transfert et le dernier, l'enfant compte au plus 15 images. Avec la version 0.10.0, il en compte 88 à 5 ms.

## 0.10.0 - 2026-10-23

Cette version corrige le câble link distant : les échanges Pokémon (Émeraude, Rubis, Saphir, et Rouge, Bleu, Or, Argent en Game Boy) finissaient en « Erreur de communication ». Le protocole du câble passe en version 2, incompatible avec la 0.9 : les deux appareils doivent se mettre à jour. L'API C ne change pas ; le format des états non plus.

### Corrigé

- **Câble link distant : une réponse donnée trop tôt.** La console qui ne cadence pas répondait dès la lecture du message. Deux transferts lus d'affilée, entre deux images notamment, recevaient la même donnée : son jeu n'avait pas encore traité le premier. Pokémon, qui enchaîne neuf transferts par image, voyait des données en double et coupait la liaison.
  - Chaque transfert porte désormais l'écart, en cycles, depuis le précédent chez la console qui cadence. L'autre n'y entre pas avant que sa propre horloge ait avancé d'autant depuis le transfert précédent : son jeu a eu le temps de préparer la donnée suivante, comme sur deux consoles. Une attente ne dépasse jamais la durée du plus long transfert GBA, ou une demi-image en Game Boy.
  - Entre deux images, ou console en pause, `ravenemu_remote_link_service` fait avancer la console jusqu'à ce cycle au lieu de laisser l'autre attendre l'image suivante. L'image suivante reprend là où elle en est.
  - Mesuré sur un échange Pokémon Rubis ↔ Émeraude entre deux consoles tenues à 60 images par seconde : l'échange va jusqu'au bout sans erreur. La console qui cadence garde 60 images par seconde sans latence, environ 46 avec 2 ms d'aller-retour et 17 avec 6 ms pendant les transferts.

### Modifié

- **Protocole du câble distant, version 2.** Le transfert passe à 18 octets : il gagne l'écart depuis le transfert précédent (u32). Un appareil en version 1 voit le câble incompatible.
- `LinkPort::link_clock()` donne l'horloge d'un port série Game Boy ; `RemoteLink::Transfer` gagne `interval`.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés.
- **API C : version 0**, inchangée ; **API C++** : `LinkPort` gagne une méthode virtuelle, recompiler le code qui en dérive. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.10)`.

### Tests

- `ravenemu_remote_link` : rafales comme celles de Pokémon, l'enfant ou l'esclave tournant comme dans une application (une image, puis il dort et son câble est servi), à 0, 5 et 20 ms de latence.
  - GBA : 16 transferts multijoueur, chaque numéro de l'enfant reçu une fois et dans l'ordre.
  - Game Boy : 16 octets d'un maître GB vers un esclave GBC, de même.
  - Les deux échouent avec la version 0.9.0.

## 0.9.0 - 2026-10-22

Cette version ajoute le câble link distant : une console se relie à celle d'un autre appareil, deux téléphones par exemple, l'application transportant les messages. L'API C et l'API C++ s'enrichissent sans rien casser ; le format des états ne change pas.

### Ajouté

- **Câble link distant** ([docs/remote_link.md](docs/remote_link.md)).
  - API C : `ravenemu_remote_link_create`, `_receive`, `_set_connected`, `_state`, `_service`, `_destroy`. L'application livre les messages dans l'ordre et sans perte (TCP, par exemple) et branche ou débranche le câble.
  - La console qui cadence un transfert envoie sa donnée et attend la réponse de l'autre en temps réel, au cycle exact du transfert : son temps émulé ne bouge pas, le jeu ne voit aucun retard. L'autre répond quand elle lit le message, comme une console qui attendait l'horloge d'un partenaire. Les deux appliquent la même décision.
  - Game Boy et Game Boy Color : un octet par transfert, horloge normale ou rapide, collisions de deux consoles qui cadencent.
  - GBA : deux joueurs, multijoueur (le joueur 0 est le parent) et mode normal 8 ou 32 bits ; les lignes d'état SD et SI suivent celles de l'autre console.
  - Un petit protocole versionné : annonce, transfert, réponse, lignes d'état. Une autre version ou une autre famille de consoles laisse le câble sans effet.
- **`ravenemu_link_wanted()`** : le jeu se sert de son port link (transfert demandé ou attendu dans les trois dernières secondes, ou GBA en mode multijoueur). Une application peut ne chercher un partenaire qu'à ce moment.
- API C++ : `RemoteLink`, `Core::connect_remote_link()`, `Core::service_remote_link()`, `Core::link_wanted()`.

### Modifié

- GBA : le port série passe par une interface `SerialLink`, que partagent le câble local et le câble distant. Le câble local se comporte comme avant.
- `LinkPort` donne l'octet et les bits restants du transfert en cours ; `LinkEndpoint` peut lire un transport extérieur (`poll()`).
- La bibliothèque commune se lie aux fils du système (`Threads::Threads`), que le paquet CMake demande.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés. Le câble distant n'entre pas dans l'état d'une console.
- **API C : version 0**, ajouts seulement ; **API C++** : ajouts seulement. Le paquet CMake se demande avec `find_package(RavenCore 0.9)`.

### Tests

- `gbc_raven_core` :
  - deux ports Game Boy reliés par deux câbles distants : octets échangés, interruptions, transfert sans câble ;
  - collision de deux consoles qui cadencent, partenaire qui n'attend pas, débranchement pendant une attente ;
  - protocole : annonce, refus d'une autre famille ou version, messages mal formés.
- `ravenemu_remote_link`, nouveau, par l'API C : deux consoles sur deux fils, reliées par un faux réseau à 0, 5 et 20 ms de latence.
  - Game Boy : un maître et un esclave échangent leurs octets.
  - GBA : transfert multijoueur, même résultat que le câble local.
  - Exclusion du câble local, paramètres refusés, destruction dans les deux ordres.

## 0.8.0 - 2026-10-21

Cette version complète la carte mémoire RetroAchievements de la Game Boy et de la Game Boy Color ([#29](https://github.com/GhostPunishR/RavenCore/pull/29)) et active l'horloge des ROM Pokémon modifiées ([#28](https://github.com/GhostPunishR/RavenCore/pull/28)). L'API et le format des états ne changent pas.

### Ajouté

- **Game Boy et Game Boy Color : carte mémoire RetroAchievements complète.** La banque de ROM paginée (0x4000-0x7FFF) et les registres d'E/S (0xFF00-0xFF7F) rejoignent la carte, comme dans la table de rcheevos. Un succès qui les lit n'est plus signalé non pris en charge. Cela vaut pour les cœurs Libretro et pour `read_achievement_memory()`, que RavenEmu utilise.
  - Les registres d'E/S se lisent par le même code que les lectures du CPU, sans effet de bord sur l'émulation.
  - Le détail de la carte, ses limites et ses tests sont dans [docs/retroachievements.md](docs/retroachievements.md).

### Corrigé

- **Libretro, Game Boy : première fenêtre de ROM figée.** Elle n'était copiée qu'au démarrage, au reset et au chargement d'un état. Le MBC1 en mode 1 et le MMM01 la commutent pourtant en cours de partie : un succès y lisait alors l'ancienne banque. Les deux fenêtres sont maintenant recopiées à chaque image.
- **GBA : horloge des ROM Pokémon modifiées** ([#28](https://github.com/GhostPunishR/RavenCore/pull/28)). Les pilotes compatibles CFRU (Pokémon Unbound, par exemple) peuvent omettre le marqueur de la bibliothèque Seiko : l'horloge n'était alors pas détectée. Une ROM qui porte l'identité de Rouge Feu et un groupe de références aux trois ports du pilote série active l'horloge. Le Rouge Feu d'origine, sans horloge, reste sans. Le forçage explicite garde la priorité.

### Modifié

- **Lecture de la ROM pour les succès environ 250 fois plus rapide.** Chaque contrôleur de cartouche indique la banque visible dans chaque fenêtre, et la fenêtre se copie d'un bloc. La lecture du CPU passe par ce même calcul. Lire les deux fenêtres prend 0,3 µs au lieu de 76 sur un PC. Le MBC6 et le menu du MMM01 se lisent encore octet par octet.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés.
- **API C : version 0**, inchangée ; **API C++** inchangée. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.8)`.

### Tests

- `gb_raven_core` :
  - registres d'E/S égaux à ce qu'une ROM de test en recopie par le CPU ;
  - banque paginée choisie par un MBC5 et première fenêtre commutée par un MBC1 en mode 1.
- `gb_cartridge_mbc` : pour chaque contrôleur et chaque banque choisie, la copie d'une fenêtre est, octet pour octet, la lecture du CPU. Le test échoue si la copie oublie le décalage dans la banque.
- `libretro_smoke_gb` et `libretro_smoke_gbc` : la carte contient les deux fenêtres de ROM et les E/S, et suit un changement de banque à l'image suivante. Le test échoue si la première fenêtre n'est plus recopiée à chaque image.

## 0.7.1 - 2026-10-18

Cette version active RetroAchievements dans les cœurs Libretro ([#27](https://github.com/GhostPunishR/RavenCore/pull/27)). L'API et le format des états ne changent pas.

### Ajouté

- **Libretro : RetroAchievements.** Les trois cœurs annoncent la prise en charge des succès et déclarent à RetroArch une carte mémoire (`RETRO_ENVIRONMENT_SET_MEMORY_MAPS`), aux adresses de la console et dans la disposition de rcheevos :
  - **GBA :** IWRAM en 0x03000000, EWRAM en 0x02000000, et puce de sauvegarde en 0x0E000000 (64 Kio au plus).
  - **Game Boy et Game Boy Color :** banque 0 de la ROM, VRAM, RAM de cartouche dans toutes ses banques, WRAM (son miroir y renvoie), OAM, HRAM et IE, et banques 2 à 7 de la WRAM de la Game Boy Color.

  RetroArch garde des pointeurs vers cette mémoire pendant toute la partie, alors que RavenCore recrée sa machine à chaque reset et à chaque chargement d'état. RetroArch lit donc une copie de l'espace de RetroAchievements, rafraîchie après chaque image (quand les succès sont évalués), après un reset et après un chargement d'état. Une écriture du frontend dans cette copie n'atteint pas le jeu : les codes de triche restent non pris en charge.
  - Sur Game Boy, la banque de ROM paginée et les registres d'E/S ne sont pas exposés : un succès qui les lit est signalé comme non pris en charge. La banque 0 est copiée telle qu'elle est au démarrage, au reset et au chargement d'un état. La relire à chaque image, à travers le contrôleur de la cartouche, coûterait environ 2 % du temps d'une image.
  - Chaque région est découpée en descripteurs dont la longueur est une puissance de deux et le départ aligné sur elle : c'est ce qu'exige `libretro.h` sans masque `select`, et RetroArch rejette sinon toute la carte (OAM, banques de la WRAM GBC, RAM de cartouche). Relevé par la revue Codex.
  - Les fichiers `.info` indiquent `memory_descriptors = "true"`.

  Vérifié en local avec le code de rcheevos qui relie un cœur Libretro aux succès dans RetroArch (`rc_libretro`), compilé hors du dépôt. Il retrouve les régions GBA et Game Boy Color, y compris après le pré-traitement que RetroArch applique à la carte, et chaque octet lu par ce chemin est celui que rend le cœur. Pas encore essayé en jeu dans RetroArch.

### Modifié

- **Lecture de l'espace de RetroAchievements environ 16 fois plus rapide** (`read_achievement_memory()`, `ravenemu_read_achievement_memory()`) : elle copie la mémoire par blocs au lieu d'octet par octet. Lire tout l'espace d'un jeu GBA prend 24 µs au lieu de 390 sur un PC. Les octets rendus ne changent pas.

### Compatibilité des états instantanés

- **GBA : format 16** et **GB/GBC : format 11**, inchangés.
- **API C : version 0**, inchangée. Le paquet CMake se demande toujours avec `find_package(RavenCore 0.7)`.

### Tests

- `libretro_smoke_gb`, `libretro_smoke_gbc` et `libretro_smoke_gba` vérifient plusieurs points :
  - les succès sont annoncés et la carte mémoire est déclarée aux adresses de la console, en descripteurs que RetroArch accepte ;
  - la sauvegarde et la RAM de cartouche y apparaissent ;
  - un compteur en mémoire de travail y suit chaque image, garde son adresse, et repart d'un état rechargé comme d'un reset.
- `gb_raven_core` et `gba_raven_core` vérifient qu'une lecture qui franchit une frontière de région rend les mêmes octets que des lectures d'un octet.

## 0.7.0 - 2026-10-18

Cette version donne aux registres d'E/S et au port série GBA les valeurs que relit la console, au drapeau de H-Blank son instant, et au Halt du BIOS sa sortie ([#26](https://github.com/GhostPunishR/RavenCore/pull/26)). Le format des états GBA change ; l'API ne change pas.

### Corrigé

- **GBA : relecture des registres d'E/S.** Le CPU relisait chaque registre tel qu'il l'avait écrit. Il relit désormais ce que décrit GBATEK ; les bits inutilisés, que GBATEK ne détaille pas, ont été relevés sur console par la suite de tests de mGBA.
  - Les bits inutilisés se lisent 0 : BG0CNT et BG1CNT (bit 13), WININ, WINOUT, BLDCNT, BLDALPHA, registres du son, DMAxCNT_H, DISPSTAT (bits 6 et 7), WAITCNT (bit 15 : cartouche GBA) et JOYCNT.
  - Les parties en écriture seule aussi : durée, fréquence et départ des canaux du son, remises à zéro des FIFO, HALTCNT.
  - SOUNDCNT_X indique les canaux du son en cours, que le jeu ne peut pas écrire.
  - Un registre en écriture seule ou un emplacement inutilisé rend le bus ouvert quand tout son mot de 32 bits est illisible (défilements, matrices, fenêtres, MOSAIC, BLDY, FIFO, adresses des DMA), 0 sinon (DMAxCNT_L, 0x066…), comme le décrit GBATEK (« Reading from Unused or Write-Only I/O Ports »).
- **GBA : son éteint.** Quand le bit 7 de SOUNDCNT_X passe à 0, les registres du PSG (0x60 à 0x81) repartent de zéro, et ils ignorent ensuite les écritures jusqu'à ce que le son soit rallumé, comme le décrit GBATEK. Le réglage interne des canaux (volume, fréquence, DAC de l'onde, bruit) repart de zéro avec eux. Un canal déclenché pendant l'arrêt, ou relancé après sans nouveau réglage, ne part donc plus au rallumage. Relevé par la revue Codex.
- **GBA : relecture du port série selon son mode** (GBATEK, valeurs sans câble relevées sur console par la suite de mGBA).
  - SIODATA32 ne se lit qu'en mode normal 32 bits.
  - En multijoueur, SIOMULTI0-3 rendent les données reçues : une écriture du CPU ne les change pas, la console relit 0. L'écriture reste dans SIODATA32, qu'un passage en mode normal 32 bits retrouve.
  - SIOCNT : le bit 15 se lit 0, comme les bits 4 à 6 hors multijoueur. En UART, non émulé, il indique une FIFO de réception vide.
  - RCNT : les bits 9 à 13 se lisent 0. Hors mode GPIO, les bits 0 à 3 donnent l'état des lignes SC, SD, SI et SO.
- **GBA : drapeau de H-Blank.** Le bit 1 de DISPSTAT ne se lève qu'à 1006 cycles de la ligne, 46 après la fin du tracé (GBATEK, « DISPSTAT »). L'IRQ de H-Blank reste à 960 cycles, mais elle vient désormais à chaque ligne, VBlank compris. GBATEK se contredit sur ce point ; la console la lève pendant le VBlank, comme le relève la suite de mGBA. Le DMA de H-Blank ne part toujours qu'aux lignes visibles.
- **GBA : sortie du Halt du BIOS.** Sur console, le Halt du BIOS (SWI 2) ne rend pas la main au jeu dès le réveil : le gestionnaire d'IRQ passe, puis le BIOS sort de sa fonction. Le BIOS de RavenCore rendait la main aussitôt. Le jeu reprend désormais 27 cycles plus tard, comme sur la console : la suite de mGBA le mesure en attendant par Halt la fin d'un transfert série. Ce qui ressemblait à 27 cycles d'avance du port série, à tous les débits, venait de là.

Sur la suite de mGBA lancée en local, hors du dépôt et de la CI :
- I/O read passe de 11 à 130 cas sur 130 ;
- SIO R/W passe de 7 à 90 sur 90 ;
- SIO timing passe de 0 à 8 sur 8 ;
- Misc. edge passe de 0 à 2 sur 12.

Les autres mesures du test de H-Blank dépendent de la vitesse de ses boucles et restent à quelques cycles de la console. Les autres suites ne changent pas, et le cœur n'exécute que 0,08 % d'instructions de plus sur Pokémon Émeraude. Le câble link entre Pokémon Émeraude et Rubis fonctionne toujours (vérifié en local, ROM et sauvegardes jamais publiées).

### Compatibilité des états instantanés

- **GBA : format 16.** L'état garde l'instruction qui suit un Halt du BIOS en cours, et SIOMULTI0-3, désormais distincts de SIODATA32. Les états aux formats 11 à 15 se rechargent : un Halt en cours y rend la main dès son réveil, et SIOMULTI0-3 y reprennent la valeur rangée avec SIODATA32. Un état au format 16 ne se recharge pas dans une version 0.6.x.
- **GB/GBC : format 11**, inchangé.
- **API C : version 0**, inchangée ; **API C++** inchangée. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.7)`.

### Tests

- `gba_raven_hardware` écrit puis relit les registres d'E/S : bits inutilisés, parties en écriture seule, bus ouvert ou 0, SOUNDCNT_X. Il relit aussi le port série dans chacun de ses modes, aux valeurs relevées sur console.
- `gba_raven_timing` vérifie que le drapeau de H-Blank se lève à 1006 cycles, que l'IRQ part à 960, y compris pendant le VBlank, et qu'après un Halt du BIOS le jeu reprend 27 cycles plus tard qu'après un arrêt par HALTCNT.
- `gba_raven_core` reprend au même cycle un état pris pendant un Halt du BIOS, et garde SIOMULTI0-3 dans un état.
- `gba_raven_sensors` vérifie le format 16 et recharge un état au format 15.

## 0.6.0 - 2026-10-18

Cette version donne aux IRQ et aux timers GBA les instants de la console, et fait fonctionner le câble link entre Pokémon Émeraude et Rubis ([#25](https://github.com/GhostPunishR/RavenCore/pull/25)). Le format des états GBA change ; l'API ne change pas.

### Corrigé

- **GBA : câble link entre Pokémon Émeraude et Rubis ou Saphir.** La connexion échouait au Club Link (« Erreur de connexion »), alors que deux Émeraude se reliaient. Deux défauts du BIOS de RavenCore faisaient perdre à Rubis des IRQ série, donc le compte des transferts, si bien que ses sommes de contrôle tombaient une case trop tôt :
  - IntrWait et VBlankIntrWait gardaient le CPU arrêté jusqu'à l'IRQ attendue, sans servir les autres. Sur console, toute IRQ réveille le BIOS : le gestionnaire du jeu s'exécute, puis l'attente reprend (GBATEK, « IntrWait »). C'est désormais le cas : le gestionnaire revient sur le SWI, qui reprend l'attente sans effacer les drapeaux déjà notés.
  - Une longue fonction du BIOS (CpuSet, CpuFastSet, décompression) prenait tout son temps d'un bloc, et deux IRQ survenues pendant ce temps n'en faisaient qu'une. Le BIOS d'origine exécute ces fonctions avec les IRQ de l'appelant, qui les interrompent. RavenCore fait toujours la copie d'un coup, mais son temps s'écoule ensuite, avant l'instruction qui suit le SWI, et une IRQ peut l'interrompre. La durée totale ne change pas.

  Vérifié en local avec les ROM et sauvegardes de l'utilisateur, jamais publiées : Émeraude et Rubis entrent ensemble au Centre Troc, dans les deux ordres, et y échangent un Pokémon. Deux Émeraude se relient toujours.
- **GBA : instant où le CPU prend une IRQ.** Le CPU ne prend plus une IRQ dès la fin de l'instruction pendant laquelle elle se lève. Il attend que la ligne d'IRQ (IME, et une source à la fois dans IE et IF) soit levée depuis 4 cycles, puis entre dans l'exception, ce qui coûte 2 cycles internes de plus qu'un saut ; l'unité de préchargement de la cartouche lit pendant ces cycles. Les deux durées sont calées sur des valeurs mesurées sur console : la suite de tests de mGBA les publie, et RavenCore la lance en local, hors du dépôt et de la CI. Une IRQ de timer laisse ainsi encore passer trois NOP, comme sur la console, et son gestionnaire arrête le timer au même cycle.
- GBA : un jeu arrêté par Halt, IntrWait ou VBlankIntrWait ne reprend qu'après son gestionnaire d'IRQ. Le CPU arrêté attend que la ligne soit synchronisée avant de repartir, au lieu d'exécuter d'abord une instruction du jeu.
- GBA : le vecteur d'IRQ du BIOS est celui de la console. Le mot en 0x18 saute en 0x128, où commence le gestionnaire (GBATEK, « BIOS Interrupt Handling »). Une IRQ coûte donc aussi ce saut.
- GBA : une recharge de timer écrite dans TMxCNT_L ne sert qu'à partir du cycle suivant. Un débordement dans le cycle même de l'écriture recharge encore l'ancienne valeur. Une écriture 32 bits qui donne la recharge et démarre le timer le fait partir de la nouvelle recharge.
- GBA : quand une IRQ se lève, le BIOS de RavenCore la note en 0x03007FF8 directement en IWRAM. Il passait par le bus, ce qui comptait 2 cycles d'accès de trop dans l'instruction qui levait l'IRQ, par exemple une écriture dans IME.

Sur la suite de mGBA lancée en local, timer-irq passe de 54 échecs à 0, et timers de 561 à 349. Les échecs restants viennent d'IRQ prises coup sur coup : chaque IRQ supplémentaire y arrive environ un cycle trop tard. Les autres suites ne changent pas. Le suivi de la ligne d'IRQ et le temps interruptible du BIOS ne coûtent que 0,2 % d'instructions de plus sur Pokémon Émeraude.

### Compatibilité des états instantanés

- **GBA : format 15.** L'état garde les recharges de timer écrites mais pas encore en service, l'âge de la ligne d'IRQ, et le temps restant d'une fonction du BIOS. Un état pris pendant qu'une IRQ se synchronise, ou pendant une copie du BIOS, reprend ainsi au même cycle. Les états aux formats 11 à 14 se rechargent ; une IRQ en attente y est prise sans délai, comme avant. Un état au format 15 ne se recharge pas dans une version 0.5.x.
- **GB/GBC : format 11**, inchangé.
- **API C : version 0**, inchangée ; **API C++** inchangée. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.6)`.

### Tests

- `gba_raven_timing` vérifie qu'une IRQ levée pendant des NOP en IWRAM en laisse passer quatre, puis que l'entrée et le saut vers 0x128 prennent 5 cycles. Pendant ces cycles, l'unité de préchargement de la cartouche lit la ROM du jeu interrompu. Il vérifie aussi qu'un Halt réveillé par un timer laisse passer le gestionnaire avant le jeu, et qu'une recharge de timer ne sert qu'un cycle après son écriture, même reprise d'un état. Il contrôle que le BIOS note une IRQ sans prendre de cycles. Enfin, il vérifie qu'un timer est servi pendant VBlankIntrWait, et pendant un CpuFastSet de 16 Kio dont la durée reste celle de la copie, sauf quand le jeu masque les IRQ.
- `gba_raven_core` lève une IRQ de VCount à chaque fin de trame. Un état pris avant qu'elle ne soit synchronisée doit reprendre au même cycle. Un état pris pendant une boucle de CpuFastSet interrompue par un timer aussi.
- `gba_raven_sensor` vérifie le format 15 et recharge un état au format 14.

## 0.5.2 - 2026-10-17

Cette version donne aux fonctions ArcTan, ArcTan2 et Div du BIOS GBA les valeurs de la console ([#24](https://github.com/GhostPunishR/RavenCore/pull/24)). L'API et le format des états ne changent pas.

### Corrigé

- GBA : ArcTan et ArcTan2 du BIOS (SWI 0x09 et 0x0A) rendent les angles de la console. Le BIOS n'évalue pas l'arc tangente exacte, mais un polynôme en virgule fixe 1.14 par la méthode de Horner, sur 32 bits signés ; RavenCore calculait l'angle exact en virgule flottante et rendait donc souvent une ou deux unités de trop ou de moins. ArcTan lit désormais r0 en entier, comme le BIOS, et laisse en r1 et r3 les valeurs intermédiaires de la console ; ArcTan2 laisse le r1 d'ArcTan et 0x170 en r3.
- GBA : Div et DivArm (SWI 0x06 et 0x07) par zéro se comportent comme le BIOS d'origine, qui ne teste pas ce cas. 0/0, 1/0 et -1/0 rendent le signe du numérateur (1 pour 0), le numérateur en reste et 1 en r3. Au-delà, sa boucle d'alignement ne finit jamais : la console reste bloquée dans le BIOS, IRQ masquées, et RavenCore aussi désormais (d'après la [GBA BIOS Reference](https://retrointernals.github.io/gba-bios-reference/swi_06_div/), documentation comportementale vérifiée sur console).

### Tests

- `gba_raven_hardware` vérifie ArcTan, ArcTan2 et Div appelés par `swi`. Il contrôle des valeurs calculées à la main : ArcTan(1) vaut exactement π/4, avec le polynôme à 0x8000. Il vérifie aussi que l'approximation reste à moins de 1,4 unité de l'arc tangente exacte sur [−1, 1], et ArcTan2 à moins de 3 unités de l'angle exact sur 20 000 points. Enfin, il contrôle les quadrants, la division par zéro (résultats de 0/0, 1/0 et -1/0, blocage au-delà) et le débordement de -0x80000000 / -1.

## 0.5.1 - 2026-10-17

Cette version donne au drapeau C des multiplications GBA la valeur du matériel et ajoute une batterie de cycles CPU tirée de GBATEK ([#23](https://github.com/GhostPunishR/RavenCore/pull/23)). L'API et le format des états ne changent pas.

### Corrigé

- GBA : après MULS, MLAS, UMULLS, UMLALS, SMULLS, SMLALS et le MUL Thumb, le drapeau C n'est plus laissé inchangé. Il prend la valeur que produit l'ARM7TDMI : un bit de la rangée des retenues de son multiplieur de Booth, simulé rangée par rangée (`cpu/booth_multiplier.hpp`). Le modèle matériel vient de l'analyse publiée par zayd en 2024 et des brevets ARM qu'elle cite ; le code est écrit pour RavenCore. Il ne tourne que pour les multiplications qui modifient les drapeaux, et ne change ni les résultats ni les cycles.

### Tests

- `gba_raven_cycles` mesure les cycles CPU de 41 instructions ou courts blocs ARM et Thumb (ALU, multiplications, accès à l'IWRAM, à l'EWRAM et à la ROM, sauts, bug du préchargement désactivé, frontière des 128 Kio de la cartouche), plus l'écart lu sur le timer 0 entre deux lectures. Chaque valeur attendue est une somme tirée des tables de GBATEK. Le test s'exécute dans la CI, sans ROM externe.
- `gba_raven_cpu` vérifie que les rangées du multiplieur de Booth somment au produit exact, accumulateur compris, sur 60 000 opérandes des six formes. Il vérifie aussi que la boucle compte le m de GBATEK, et que MUL sur quatre cycles lève C exactement quand les deux bits hauts de Rs valent 10. Enfin, il contrôle le drapeau C laissé par chaque forme exécutée sur le CPU.

## 0.5.0 - 2026-10-17

Cette version émule le câble link GBA et le tampon de préchargement de la cartouche ([#22](https://github.com/GhostPunishR/RavenCore/pull/22)), et compte le temps du processeur GBA au cycle près. Le format des états GBA change ; l'API C gagne le câble link sans rien retirer.

### Ajouté

- **Câble link entre consoles d'une même application.** `connect_link_cable()` en C++, `ravenemu_link_create()` et `ravenemu_link_run_frame()` dans l'API C relient deux Game Boy ou Game Boy Color (mélangées si besoin), ou deux à quatre GBA. Les consoles reliées avancent ensemble, une image chacune par appel, à tour de rôle par tranches : une ligne (456 cycles, moins qu'un bit à 8 kHz) sur Game Boy, de sorte que l'autre console est prête avant l'arrivée des bits et répond à temps. Usage visé : deux jeux côte à côte sur un même appareil, pour échanger ou se battre.
- **GBA : câble link, modes multijoueur et normal** (GBATEK, « SIO Multi-Player Mode » et « SIO Normal Mode »).
  - **Multijoueur** : la console parente (la première) lance le transfert ; chaque console reçoit les quatre valeurs dans SIOMULTI0 à 3, 0xFFFF pour une place vide, puis son interruption. SIOCNT indique la console parente (SI), les consoles prêtes (SD) et le numéro de chaque console. La durée d'un transfert suit les mesures sur console publiées par mGBA, selon le débit et le nombre de consoles : à 115200 bauds, 3140 cycles seule, 5755 à deux.
  - **Normal 8 et 32 bits** : la console à horloge interne cadence celle qui attend avec une horloge externe, et toutes deux échangent leurs données. SI suit la ligne SO de l'autre console, basse quand elle attend.
  - **Cadence** : les consoles avancent par tranches de 1024 cycles, à tour de rôle, celle qui a lancé le dernier transfert en premier. Un transfert multijoueur dure plus qu'une tranche : chaque console lit les autres et reçoit le résultat au cycle exact de sa propre horloge. Un transfert en mode normal plus court qu'une tranche lit l'autre console là où elle en est. Chaque transfert porte un numéro : une console ne reçoit que le résultat de celui qu'elle attend, même quand plusieurs se suivent de près. Débranché, le câble rend à chaque console les bits d'état de SIOCNT d'une console seule.
  - **Sans câble**, une console en multijoueur se lit désormais enfant, SI tiré à 1 comme sur la console ; elle termine toujours seule un transfert qu'elle lance.
- **GBA : tampon de préchargement de la cartouche** (WAITCNT bit 14, GBATEK « GamePak Prefetch »). Pendant que le CPU n'utilise pas le bus de la cartouche (cycles internes, accès à la RAM ou aux registres), une unité lit d'avance jusqu'à huit demi-mots de code à la suite de la dernière instruction lue en ROM. Une instruction déjà lue coûte alors 1 cycle, celle en cours de lecture le reste de sa lecture. Un saut vide le tampon ; un accès de données à la cartouche arrête l'unité, et attend d'un cycle s'il tombe sur le dernier cycle d'un demi-mot en cours. Le tampon remplace l'approximation précédente, qui rendait gratuite toute lecture séquentielle en ROM dès que le préchargement était activé, comme le font presque tous les jeux du commerce : leur code tourne désormais à la cadence de la console.

### Corrigé

- **GBA : durée des instructions.** Chaque accès au bus coûte désormais 1 cycle plus ses attentes, et une instruction n'y ajoute que ses cycles internes. Les chargements simples (LDR, LDRH, LDRB, LDRSB, LDRSH, sauf LDR relatif à PC en Thumb), POP et LDMIA en Thumb retrouvent le cycle interne qui leur manquait ; STM en ARM perd le cycle de trop qu'il comptait. Le premier accès de chaque bloc de 128 Kio de la cartouche est non séquentiel.
- **GBA : préchargement désactivé.** Sans tampon, l'instruction qui suit un cycle interne en ROM est relue hors séquence (GBATEK, « Prefetch Disable Bug »).
- **GBA : timers et registres d'E/S au cycle près.** Un timer compte à partir de 2 cycles après l'écriture qui l'active. Les périphériques sont avancés jusqu'au cycle exact d'un accès aux registres, au milieu de l'instruction, et non plus à sa fin.
- **GBA : registres d'E/S répétés dans toute leur région.** Seuls 0x04000000 à 0x040003FF répondent ; 0x04xx0800 rend la valeur du contrôle mémoire (0x0D000020). Ailleurs, une lecture rend le bus ouvert et une écriture se perd. Une trace de débogage écrite à 0x04FFF600, comme celle de mGBA, écrasait sinon le registre IE et bloquait le programme en attente d'interruption.

Mesures avec la suite de test de mGBA (licence MIT, exécutée en local) : les échecs de la suite « Timing » passent de 785 à 340, ceux de « Timers » de 591 à 561 et ceux de « Timer IRQ » de 90 à 54. Tous les échecs restants de la suite Timing concernent la durée des appels du BIOS et des DMA, qui ne sont pas encore comptées au cycle près.

### Modifié

- **GBA : environ 5 % plus lent** sur Pokémon Émeraude (3,30 ms → 3,50 ms par image sur un PC), le prix du tampon de préchargement. Grand Theft Auto et Zelda gardent la même vitesse. La fenêtre de lecture d'instructions reste désormais ouverte après un saut ou un accès de données dans la même zone, ce qui compense une bonne partie du surcoût.

### Compatibilité des états instantanés

- **GBA : format 14.** L'état garde le tampon de préchargement, le démarrage des timers et un transfert en cours sur le câble link. Les états au format 13 (versions 0.4.x) se rechargent, tampon vide. Un état au format 14 ne se recharge pas dans une version 0.4.x. L'état d'une console reliée ne contient qu'elle : un transfert en cours avec une autre console, rechargé alors que le câble est passé à un autre transfert, se termine comme sans câble, sans se mêler au transfert suivant.
- **GB/GBC : format 11**, inchangé.
- **API C : version 0**, inchangée : les fonctions du câble link s'ajoutent sans rien changer aux autres. **API C++** : `Core` gagne la méthode virtuelle `create_link_cable()`, ce qui change sa table virtuelle ; recompiler le code qui dérive de `Core`. Le paquet CMake se demande désormais avec `find_package(RavenCore 0.5)`.

## 0.4.1 - 2026-10-16

Cette version corrige le redémarrage des DMA GBA ([#21](https://github.com/GhostPunishR/RavenCore/pull/21)), qui laissait GTA Advance sur un écran noir au début d'une nouvelle partie, garde l'heure réglée par un jeu GBA dans sa sauvegarde et accélère le cœur GBA. L'API et le format des états ne changent pas ; la sauvegarde d'un jeu GBA à horloge gagne 16 octets.

### Corrigé

- **GBA : réécriture du contrôle d'un DMA déjà actif.** Un canal ne recharge ses adresses et ne lance un transfert immédiat que quand le bit 15 de son contrôle passe de 0 à 1, comme le décrit GBATEK. Le cœur relançait le canal à chaque écriture où ce bit valait 1. GTA Advance arrête son DMA de son en réécrivant `0xB600` en `0x8400`, bit 15 gardé, avant d'effacer ce bit : le cœur lançait alors 0x4000 mots depuis FIFO A à travers tous les registres d'E/S, et le jeu restait sur un écran noir après le choix du nom. Une réécriture garde désormais le canal en l'état et ne change que ses réglages.
- **GBA : réglages de l'horloge de la cartouche perdus.** L'heure réglée par un jeu et le registre d'état de l'horloge n'étaient gardés que dans les états instantanés : au chargement suivant de la ROM, comme après un reset, l'horloge revenait à l'heure de l'appareil. Ils suivent désormais la sauvegarde, dans le bloc de 16 octets que mGBA place après la mémoire de la puce : date et heure du jeu, registre d'état, puis heure de l'appareil au même instant. Un réglage changé par le jeu marque la sauvegarde à réécrire, et le reset reprend les réglages en cours.
- **GB/GBC et GBA : sauvegarde perdue après un reset.** Le reset gardait la mémoire de sauvegarde mais la marquait comme enregistrée, même quand le frontend ne l'avait pas encore écrite. Sauvegarder dans le jeu, faire un reset avant l'écriture automatique puis quitter perdait donc la sauvegarde. Une écriture en attente reste désormais à enregistrer. Le compteur de générations continue au lieu de repartir de zéro : une génération rendue avant le reset ne peut plus acquitter une écriture qui le suit.

### Modifié

- **GBA : environ 12 % plus rapide** sur Pokémon Émeraude (3,76 ms → 3,30 ms par image sur un PC). Le bus cherchait le type de la puce de sauvegarde par `dynamic_cast` à chaque accès 16 bits ; il la classe désormais une fois, à la création de la cartouche. Le résultat de l'émulation ne change pas.
- Code : décompressions du BIOS GBA (BitUnPack, LZ77, Huffman, RLE, filtres différentiels) dans `bios/decompression.hpp`, avec un test pour chacune ; fichiers les plus denses reformatés à une instruction par ligne (`.clang-format`). Ni le comportement ni le code compilé du formatage ne changent.

### Compatibilité des états instantanés

- **GBA : format 13** et **GB/GBC : format 11**, inchangés : les états créés avec la version 0.4.0 se rechargent. L'état d'activation de chaque canal DMA se déduit des registres d'E/S restaurés.
- **API C : version 0**, inchangée. Le paquet CMake se demande toujours avec `find_package(RavenCore 0.4)`.

### Compatibilité des sauvegardes

- **GBA, jeux à horloge** (Pokémon Rubis, Saphir et Émeraude, Boktai, etc.) : la sauvegarde rendue par `snapshot_battery_ram()`, `ravenemu_copy_battery_generation()` et le `SAVE_RAM` de Libretro est la mémoire de la puce suivie du bloc de 16 octets de mGBA. Une sauvegarde sans ce bloc, d'une version précédente ou d'un autre émulateur, se charge comme avant, horloge à l'heure de l'appareil. Les versions précédentes de RavenCore et mGBA relisent les nouvelles sauvegardes.
- Les autres jeux GBA et tous les jeux GB/GBC gardent exactement la même sauvegarde.

## 0.4.0 - 2026-10-16

Cette version retire les derniers restes de l'ancien nom, RavenEmu Cores ([#20](https://github.com/GhostPunishR/RavenCore/pull/20)). Les cibles du paquet CMake changent de nom, d'où la nouvelle version mineure. Les moteurs, l'API C et les formats des états ne changent pas.

### Supprimé

- **Ancien nom du paquet CMake** : `find_package(RavenEmuCores)` n'existe plus, il faut écrire `find_package(RavenCore)`. Il était annoncé jusqu'à la version 1.0 ; il part plus tôt, avec le reste de l'ancien nom.
- **Option `RAVENEMU_BUILD_TESTS`** : elle ne faisait que recopier `BUILD_TESTING`, qui décide seul désormais de la construction des tests.

### Modifié

- **Cibles du paquet CMake** : l'espace de noms devient `RavenCore::`. `RavenEmu::ravenemu_cores` devient `RavenCore::ravencore` et `RavenEmu::ravenemu_c_api` devient `RavenCore::ravenemu_c_api`. Un projet qui consomme une installation de RavenCore doit adapter son `target_link_libraries()`.
- **Inclusion par `add_subdirectory()` ou FetchContent** : la cible C++ `ravenemu_cores` devient `ravencore`. `ravenemu_c_api`, `ravenemu_common`, `gb_raven_core`, `gbc_raven_core` et `gba_raven_core` gardent leur nom. Le dossier `cores/` ne déclare plus son propre `project()`, vestige de l'import des moteurs depuis RavenEmu : les variables `ravenemu_cores_*` qu'il créait disparaissent. Un projet qui déclare RavenCore avec FetchContent sous le nom `ravenemu_cores`, comme RavenEmu, garde sa variable `ravenemu_cores_SOURCE_DIR`, qui vient de FetchContent.

Le préfixe `ravenemu` reste celui de l'API : fonctions C `ravenemu_*`, espace de noms C++ `ravenemu::`, en-têtes `ravenemu/`, options `RAVENEMU_*` et cœurs Libretro `ravenemu_*_libretro`.

### Compatibilité des états instantanés

- **GBA : format 13** et **GB/GBC : format 11**, inchangés : les états créés avec la version 0.3 se rechargent.
- **API C : version 0**, inchangée.
- Le paquet CMake se demande désormais avec `find_package(RavenCore 0.4)`.

## 0.3.1 - 2026-10-16

Cette version corrige le rendu des objets semi-transparents GBA ([#19](https://github.com/GhostPunishR/RavenCore/pull/19)), qui masquaient le décor de Pokémon Émeraude sous son brouillard. L'API et les formats ne changent pas.

### Corrigé

- **GBA : objets semi-transparents dans une fenêtre sans effets.** Un objet semi-transparent (mode 1 de l'attribut 0) se mélange désormais à la 2e cible même dans une fenêtre dont le bit « effets spéciaux » de `WININ`/`WINOUT` est à 0. Pokémon Émeraude couvre toute sa carte d'une telle fenêtre, si bien que son brouillard, opaque, masquait entièrement le décor. Les effets normaux restent coupés par la fenêtre.

### Compatibilité des états instantanés

- **GBA : format 13** et **GB/GBC : format 11**, inchangés : les états créés avec la version 0.3.0 se rechargent.
- **API C : version 0**, inchangée. Le paquet CMake se demande toujours avec `find_package(RavenCore 0.3)`.

## 0.3.0 - 2026-10-16

Cette version émule les capteurs des cartouches GBA ([#16](https://github.com/GhostPunishR/RavenCore/pull/16)) et rend jouables les jeux Classic NES Series ([#17](https://github.com/GhostPunishR/RavenCore/pull/17)). Le format des états GBA change, d'où la nouvelle version mineure ; l'API C ne fait que s'enrichir.

### Ajouté

- **Capteurs des cartouches GBA**, d'après GBATEK et reconnus par le code de jeu :
  - capteur solaire de Boktai 1 à 3 : compteur sur le GPIO et comparateur, de E8h dans l'obscurité à 50h en plein soleil ;
  - gyroscope de WarioWare: Twisted! : convertisseur série 12 bits sur le GPIO, 6C0h au repos, aux côtés du moteur de vibration ;
  - inclinaison de Yoshi Topsy-Turvy et Koro Koro Puzzle : registres E008000h à E008500h dans la zone SRAM.
- API C++ : `Core::cartridge_sensors()`, `set_solar_light()`, `set_rotation_speed()` et `set_gba_tilt()`. Le cœur GB signale l'accéléromètre MBC7.
- API C : `ravenemu_sensors()`, `ravenemu_set_solar_light()`, `ravenemu_set_rotation()` et `ravenemu_set_tilt()`, qui couvre aussi l'accéléromètre MBC7. Ces ajouts ne changent pas `RAVENEMU_API_VERSION`.
- Libretro : gyroscope et inclinaison GBA au stick analogique gauche, et option `ravenemu_gba_solar_light` pour la lumière du capteur solaire, modifiable en cours de partie.

### Corrigé

- **GBA : jeux Classic NES Series (Famicom Mini).** Sur une cartouche à EEPROM, la zone SRAM (`0x0E000000`) est vide : elle se lit 0xFF et les écritures s'y perdent. Le cœur y plaçait jusqu'ici une SRAM de repli. Or ces jeux écrivent puis relisent cette zone pour reconnaître une copie équipée de SRAM, et affichaient « GAME PAK ERROR » (vérifié avec The Legend of Zelda). La SRAM de repli reste quand aucun type de sauvegarde n'est détecté.

### Compatibilité des états instantanés

- **GBA : format 13**, qui ajoute l'état des capteurs en fin d'état. Les formats 12 et 11 se rechargent, capteurs à leur état initial.
- **GB/GBC : format 11**, inchangé.
- **API C : version 0**, inchangée : les nouvelles fonctions s'ajoutent sans modifier les existantes.
- Le paquet CMake se demande désormais avec `find_package(RavenCore 0.3)`.

## 0.2.0 - 2026-10-15

Cette version simplifie les noms de l'API C ([#14](https://github.com/GhostPunishR/RavenCore/pull/14)). Le changement est incompatible pour les programmes qui utilisent cette API : c'est pourquoi la version mineure augmente. Les moteurs, l'API C++, les cœurs Libretro et les formats de sauvegarde ne changent pas.

### Modifié

- Suppression des marqueurs de génération dans les noms du SDK C : fonctions et types `ravenemu_*`, constantes `RAVENEMU_*`. Par exemple, `ravenemu_v3_create()` devient `ravenemu_create()` et `RAVENEMU_V3_GBA` devient `RAVENEMU_GBA`. Les consommateurs doivent adapter leurs noms d'appel et être recompilés.
- Le paquet CMake se demande désormais avec `find_package(RavenCore 0.2)`. Avant la 1.0, seules les versions de même mineure sont compatibles : `find_package(RavenCore 0.1)` ne trouve pas cette installation.

### Compatibilité des états instantanés

- **GB/GBC : format 11**, et **GBA : format 12**, tous deux inchangés. Les états créés avec la version 0.1.2 se rechargent.
- **API C : version 0**, inchangée. `RAVENEMU_API_VERSION` reste à 0 tant que l'API est en préversion ; seuls les noms changent.

## 0.1.2 - 2026-10-13

Cette version valide RavenGB et RavenGBC sur les suites de tests publiques et corrige les bugs qu'elles ont révélés ([#13](https://github.com/GhostPunishR/RavenCore/pull/13)). Le dépôt et le paquet CMake s'appellent désormais RavenCore ([#12](https://github.com/GhostPunishR/RavenCore/pull/12)).

### Ajouté

#### Validation GB/GBC

- `public-test-roms.json` fige 198 tests issus de l'archive publique [game-boy-test-roms v7.0](https://github.com/c-sp/game-boy-test-roms/releases/tag/v7.0) : Mooneye Test Suite (profils DMG et CGB, tests MBC), les ROMs de Blargg (`cpu_instrs`, `instr_timing`, `mem_timing`, `mem_timing-2`, `halt_bug`, `interrupt_time`, `oam_bug`, `dmg_sound`, `cgb_sound`), dmg-acid2 et cgb-acid2. `fetch_test_roms.sh` télécharge l'archive et vérifie son SHA-256, puis l'orchestrateur vérifie celui de chaque ROM et de chaque capture. Avec `-DRAVENEMU_GB_TEST_ROMS=DOSSIER`, chaque test devient un test CTest `gb_rom_<id>` ; la CI Linux et la passe ASan/UBSan les exécutent. Aucune ROM n'est stockée dans le dépôt.
- `gb_conformance_runner` compare l'image à une capture RGB888 (`--expect-frame-rgb888`) dans la palette commune des captures de référence, avec les palettes de la boot ROM CGB en mode compatibilité (`--compatibility-palette boot-default`). `--expect-memory-before` exige un état intermédiaire avant d'accepter une réussite mémoire. Le runner signale l'échec Mooneye (`0x42` dans tous les registres) au lieu d'attendre le timeout.
- `conformance_manifest.py` lit les captures PNG sans dépendance externe (critère `screenshot`), accepte `memory_before` et sélectionne un test avec `--id`.

### Modifié

- Le dépôt s'appelle désormais **RavenCore** (`GhostPunishR/RavenCore`) ; les anciennes adresses `RavenEmu-Cores` redirigent.
- Le paquet CMake s'appelle désormais `RavenCore` : `find_package(RavenCore)`. Les cibles `RavenEmu::ravenemu_cores` et `RavenEmu::ravenemu_c_api` ne changent pas.
- Pour un projet qui inclut ce dépôt avec `add_subdirectory()`, les variables créées par `project()` s'appellent désormais `RavenCore_*` (par exemple `RavenCore_SOURCE_DIR`), et non plus `RavenEmuCores_*`.
- Le README est plus court et plus lisible ; la procédure de publication d'une version passe dans le [guide de contribution](https://github.com/GhostPunishR/RavenCore/blob/main/CONTRIBUTING.md).

### Obsolète

- L'ancien nom du paquet, `find_package(RavenEmuCores)`, fonctionne toujours mais affiche un avertissement de dépréciation. Il charge `RavenCore` depuis la même installation et sera retiré à la version 1.0.

### Corrigé

Ces corrections font passer les onze ROMs de Blargg qui échouaient. Le format des états instantanés GB/GBC ne change pas ; un état existant se charge comme avant.

- **Son (DMG et CGB).** Rallumer l'APU par NR52 remet le séquenceur de trames à l'étape 0, toujours cadencé par DIV (`dmg_sound` et `cgb_sound` 07).
- **Canal d'onde.** Le premier échantillon est lu 6 cycles après une période complète suivant le déclenchement (`09`, `12`). Sur DMG, la RAM d'onde n'est accessible pendant que le canal joue que juste après une lecture, et le redéclenchement ne corrompt cette RAM que si la lecture suivante tombe au cycle suivant, avec l'octet qui allait être lu (`10`).
- **Bug de corruption de l'OAM (DMG).** Une incrémentation ou décrémentation 16 bits (`INC rr`, `DEC rr`, `LD A,[HL±]`, `PUSH`, `POP`, appel d'interruption) dont la valeur tombe dans `$FE00`–`$FEFF` pendant le mode 2 corrompt l'OAM selon les formules de Pan Docs. `ADD HL,rr`, `ADD SP,e` et `LD HL,SP+e` ne la déclenchent pas. Le CGB n'est pas concerné. La ROM `oam_bug` de Blargg passe.

### Sécurité

- **HDMA GBC.** Une fois la destination arrivée en fin de VRAM, relancer un transfert sans réécrire `FF53`/`FF54` écrivait un octet après la banque, de plus en plus loin à chaque relance : la banque 1 débordait du tableau de la VRAM. L'état instantané produit était ensuite refusé au chargement. Le transfert s'arrête désormais en fin de banque, et un état pris pendant cette relance se recharge.

### Compatibilité des états instantanés

- **GB/GBC : format 11**, et **GBA : format 12**, tous deux inchangés. Les états créés avec la version 0.1.1 se rechargent.
- **API C : version 0**, inchangée.

## 0.1.1 - 2026-10-12

Cette version regroupe les travaux pour sortir RavenGBA de l'état expérimental ([#9](https://github.com/GhostPunishR/RavenCore/pull/9)) et la lecture de la mémoire pour RetroAchievements dans l'API C ([#10](https://github.com/GhostPunishR/RavenCore/pull/10)). RavenGBA reste marqué expérimental tant qu'il n'a pas été essayé sur un large panel de jeux du commerce.

### Ajouté

#### Validation GBA

- `gba_conformance_runner` exécute une ROM de test publique jusqu'à sa boucle finale, puis vérifie un registre de résultat et des mots mémoire. Il refuse une ROM dont le SHA-256 diffère de celui attendu.
- `external_test_roms.txt` fige 15 ROMs publiques sur un commit et un SHA-256 : les 10 de [jsmolka/gba-tests](https://github.com/jsmolka/gba-tests) (MIT) et les 5 de [FuzzARM](https://github.com/DenSinH/FuzzARM) (GPL-3.0, 10 000 tests ARM et Thumb aléatoires chacune). `fetch_test_roms.sh` les télécharge ; la CI Linux et la passe ASan/UBSan les exécutent. Aucune ROM n'est stockée dans le dépôt.
- `gba_cpu_test` et `gba_hardware_test` vérifient chaque comportement corrigé ; chaque test échoue si l'on retire la fonctionnalité qu'il couvre.

#### Cartouches GBA

- Vibration de Drill Dozer et de WarioWare: Twisted! (broche 3 du GPIO), reconnus par leur code de jeu. Elle est transmise à la manette par l'adaptateur Libretro et exposée par `ravenemu_rumble_active()`.
- Port série sans câble : les transferts en horloge interne et en mode multijoueur se terminent et lèvent leur interruption. Les jeux qui attendaient la fin d'un transfert ne restent plus bloqués.

#### Libretro / RetroArch

- Options du cœur GBA, appliquées au chargement du jeu : type de sauvegarde (`ravenemu_gba_save_type`) et horloge de cartouche (`ravenemu_gba_rtc`), pour les jeux dont la détection automatique échoue.

#### API C

- `ravenemu_read_achievement_memory()` lit l'espace d'adresses utilisé par RetroAchievements : carte mémoire de la console, RAM de cartouche et banques de WRAM CGB pour GB/GBC ; IWRAM, EWRAM puis sauvegarde pour GBA. La lecture n'avance pas l'émulation et ne passe pas par le bus ; une zone non exposée donne une lecture plus courte que demandé ([#10](https://github.com/GhostPunishR/RavenCore/pull/10)).
- `ravenemu_set_gba_save_type()` et `ravenemu_set_gba_rtc()` imposent le type de sauvegarde et l'horloge d'un jeu GBA ; le réglage prend effet au prochain chargement ou reset. `ravenemu_rumble_active()` indique si le moteur de vibration de la cartouche (GB MBC5 Rumble ou GBA) tourne. Ces ajouts ne changent pas `RAVENEMU_API_VERSION`.

#### Publication

- Chaque tag `vX.Y.Z` publie une release GitHub : ses notes sont la section de ce journal, et les cœurs Libretro Linux x86-64 y sont joints avec leurs fichiers `.info`.

### Modifié

- **Performances GBA.** Une image où le CPU tourne sans arrêt passe de 7,4 ms à 2,5 ms environ sur PC (code Thumb : 1,8 ms). Les périphériques avancent par lots jusqu'au prochain événement, les accès mémoire alignés vont directement au tableau concerné, et les temps d'attente viennent d'une table. Chaque optimisation a été vérifiée au bit près : l'image, le son et l'état de chaque frame sont identiques à ceux du cœur précédent sur les ROMs de test.

### Corrigé

#### CPU ARM7TDMI et bus GBA

- CMP, CMN, TST et TEQ avec S et Rd = PC copient SPSR dans CPSR.
- STR, STRH et STM de PC écrivent l'adresse de l'instruction + 12 (STM Thumb : + 6).
- LDM et STM avec une liste vide transfèrent PC et déplacent la base de 0x40. STM écrit la nouvelle base si celle-ci n'est pas le premier registre de la liste. LDM et STM avec S, sans PC, transfèrent les registres du mode utilisateur.
- LDRH non aligné effectue une rotation de 8 bits ; LDRSH non aligné charge un octet signé.
- Un pipeline de deux instructions : une écriture sur les instructions suivantes ne change plus ce qui s'exécute (code automodifiant, jeux NES Classic).
- Protection du BIOS : hors du BIOS, sa lecture renvoie le dernier mot que le pipeline y a lu.
- Une zone non câblée renvoie la dernière instruction préchargée (bus ouvert) ; une lecture au-delà de la fin de la ROM renvoie la valeur du bus d'adresse.
- Une SRAM ou une EEPROM vierge et une puce absente se lisent 0xFF. SRAM et Flash sont sur un bus 8 bits.
- MUL, MLA, UMULL et SMULL prennent un nombre de cycles qui dépend de l'opérande ; une opération avec décalage par registre coûte un cycle de plus.

#### BIOS haut niveau, PPU et DMA GBA

- Nouveaux appels : GetBiosChecksum, SoundBias, MidiKey2Freq, HardReset et CustomHalt. MultiBoot signale un échec (pas de câble) ; SoundDriverVSyncOff et On sont sans effet.
- SoftReset efface 0x03007E00 à 0x03007FFF et repart en EWRAM si l'octet 0x03007FFA est non nul (jeux MultiBoot).
- Écrire HALTCNT arrête le CPU. Un CPU arrêté se réveille sur l'événement exact qui lève son interruption, et non plus par pas de 64 cycles.
- Les sprites se dessinent dans la limite de 1210 cycles par ligne (954 si l'accès VRAM pendant le H-Blank est libéré).
- Le DMA3 en mode spécial capture la vidéo des lignes 2 à 161.
- Un état instantané repartait quelques cycles à côté après son chargement ; la reprise est désormais exacte au cycle près.

### Compatibilité des états instantanés

- **GBA : format 12.** Il ajoute le verrou de lecture du BIOS, le pipeline du CPU, la valeur du bus ouvert, le transfert série en cours et l'accès séquentiel en attente du bus. Les états au format 11 se rechargent toujours ; un état au format 12 ne se recharge pas dans la version 0.1.0.
- **Drill Dozer et WarioWare: Twisted!** : un état de la version 0.1.0, sans port GPIO, se recharge, moteur au repos.
- **GB/GBC : format 11**, inchangé.
- **API C : version 0**, inchangée : les nouvelles fonctions sont des ajouts.

### Limites connues

- GBA reste expérimental : il réussit les suites de tests publiques, mais n'a pas encore été essayé sur un large panel de jeux du commerce.
- Ne sont pas émulés : les capteurs solaire, gyroscopique et d'inclinaison de certaines cartouches GBA, le câble link GBA et le mode UART du port série, le tampon de préchargement de la cartouche et l'exception d'instruction indéfinie.
- La sauvegarde GBA est détectée par la signature de la bibliothèque du jeu, sans base de données par jeu ; les options Libretro et l'API C corrigent une détection erronée.
- RetroAchievements n'est toujours pas activé dans les adaptateurs Libretro.

## 0.1.0 - 2026-10-12

Première version de RavenCore, alors nommé RavenEmu Cores : les moteurs GB, GBC et GBA de [RavenEmu](https://github.com/GhostPunishR/RavenEmu), importés depuis le commit `312e4af` et rendus utilisables sans l'application Android. Ils sont livrés avec trois adaptateurs Libretro, une API C et un paquet CMake.

### Ajouté

#### Moteurs C++20

- **RavenGB** (Game Boy) et **RavenGBC** (Game Boy Color, mode natif et mode de compatibilité pour les cartouches GB) :
  - CPU précis au M-cycle, PPU à pipeline de pixels (FIFO), APU, timer, port série, infrarouge CGB et double vitesse.
  - Cartouches ROM seule, MBC1, MBC2, MBC3 avec horloge, MBC5 avec vibration, MBC6, MBC7 avec accéléromètre, HuC1, HuC3 et MMM01.
  - Démarrage sans boot ROM ; une boot ROM DMG/CGB acquise légalement peut être fournie.
- **RavenGBA** (Game Boy Advance, expérimental) :
  - CPU ARM7TDMI, PPU, APU (canaux PSG et Direct Sound), DMA, timers et BIOS haut niveau : aucun fichier BIOS n'est nécessaire.
  - Sauvegardes SRAM, Flash 64 et 128 Kio, EEPROM 512 o et 8 Kio, et horloge Seiko, détectées automatiquement ou imposées par l'appelant.
- Interface commune `ravenemu::Core` ([`core.hpp`](cores/common/include/ravenemu/core.hpp)) : vidéo, audio stéréo, boutons, sauvegardes batterie avec suivi des générations, états instantanés, câble link, infrarouge et lecture de la mémoire pour les succès.
- Harnais de conformité GB/GBC pour exécuter des ROMs de test externes, sans les ajouter au dépôt.

#### Libretro / RetroArch

- Trois cœurs : `ravenemu_gb_libretro`, `ravenemu_gbc_libretro` et `ravenemu_gba_libretro`, avec leurs fichiers `.info` pour RetroArch.
- Noms des boutons dans l'écran de configuration des touches de RetroArch ([#7](https://github.com/GhostPunishR/RavenCore/pull/7)).
- Vibration des cartouches MBC5 Rumble transmise à la manette ([#7](https://github.com/GhostPunishR/RavenCore/pull/7)).
- Inclinaison des cartouches MBC7 (Kirby Tilt 'n' Tumble, Command Master) pilotée par le stick analogique gauche ([#7](https://github.com/GhostPunishR/RavenCore/pull/7)).

#### API C et SDK

- API C `bridge.h` pour les frontends non C++ : chargement de ROM, image ARGB8888, audio PCM16, boutons, sauvegardes batterie et états instantanés ([#3](https://github.com/GhostPunishR/RavenCore/pull/3)).
- Vérification de version : `ravenemu_api_version()`, `RAVENEMU_API_VERSION` et `ravenemu_version()` ([#7](https://github.com/GhostPunishR/RavenCore/pull/7)).
- Suivi des écritures batterie : `ravenemu_battery_dirty()`, `ravenemu_copy_battery_generation()` et `ravenemu_acknowledge_battery()`. Un frontend n'écrit la sauvegarde que si elle a changé ([#7](https://github.com/GhostPunishR/RavenCore/pull/7)).
- En-tête C++ `sdk.hpp` avec une fabrique simplifiée.
- Paquet CMake installable : `find_package(RavenEmuCores)`, puis les cibles `RavenEmu::ravenemu_cores` ou `RavenEmu::ravenemu_c_api` ([#5](https://github.com/GhostPunishR/RavenCore/pull/5)).

#### Build, CI et documentation

- Le build se fait en Release par défaut quand ce dépôt est le projet principal ([#5](https://github.com/GhostPunishR/RavenCore/pull/5)).
- Une seule source de version, `project(VERSION)` de CMake : elle alimente les cœurs Libretro et leurs fichiers `.info` ([#7](https://github.com/GhostPunishR/RavenCore/pull/7)).
- CI sur Linux, Windows (MSVC), macOS (Apple Clang) et Android (arm64-v8a et armeabi-v7a), avec une passe ASan/UBSan et l'installation du paquet CMake ([#4](https://github.com/GhostPunishR/RavenCore/pull/4), [#6](https://github.com/GhostPunishR/RavenCore/pull/6)).
- Les actions GitHub tierces sont épinglées sur un commit précis ([#6](https://github.com/GhostPunishR/RavenCore/pull/6)).
- Test de mutation des états instantanés : des états GB, GBC et GBA altérés doivent être refusés proprement ou s'exécuter sans erreur ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- README, guide de contribution, code de conduite, politique de sécurité, modèles d'issue et de pull request, et `NOTICE.md` sur la provenance des sources.

### Corrigé

#### Sécurité : états instantanés et sauvegardes non fiables

Un état instantané ou une sauvegarde peut venir d'un tiers. Ces corrections empêchent un fichier forgé de planter ou de corrompre l'application hôte.

- Canaux audio GB/GBC : les valeurs restaurées sont bornées, et un filtre audio non fini est refusé ([#1](https://github.com/GhostPunishR/RavenCore/pull/1)).
- FIFO d'arrière-plan du PPU GB/GBC : une couleur ou une palette hors limites est refusée ([#2](https://github.com/GhostPunishR/RavenCore/pull/2)).
- Sprites retenus par le PPU GB/GBC : un index forgé lisait hors de l'OAM et plantait l'hôte à la frame suivante ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- Timers GBA : un rechargement de `0x10000` provoquait une division par zéro ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- Horloge GBA : la position de transfert, restaurée sans contrôle, indexait hors du tampon ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- MBC1, MBC2, MBC3 et MBC5 : un numéro de banque extrême débordait l'arithmétique signée. L'horloge MBC3 calcule désormais le temps écoulé sans débordement ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- Registres restants bornés aux valeurs que le matériel peut produire ([#5](https://github.com/GhostPunishR/RavenCore/pull/5)) :
  - GB : SP, PC, IF, IE, timer et compteurs du PPU.
  - GBA : touches, IE, IF et GPIO.
- Les états existants restent chargeables.

#### Sauvegardes, audio et horloge

- GBA : les états conservent maintenant les canaux PSG, les FIFO Direct Sound et les échantillons en attente. Le son reprend exactement après un chargement ([#1](https://github.com/GhostPunishR/RavenCore/pull/1)).
- GBA : une EEPROM détectée par sa signature réserve 8 Kio dès le chargement, car la signature ne distingue pas 512 o de 8 Kio. Les anciens fichiers de 512 o restent importables ([#1](https://github.com/GhostPunishR/RavenCore/pull/1)).
- GBA : la lecture audio ne coupe plus une trame stéréo en deux. Avant, une capacité impaire inversait la gauche et la droite pour toute la suite ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- MBC3 : sauvegarder la batterie ne remplace plus les registres d'horloge verrouillés par le jeu ([#2](https://github.com/GhostPunishR/RavenCore/pull/2)).

#### Build et portabilité

- L'en-tête public `ravenemu/gba/core.hpp` ne compilait pas ([#4](https://github.com/GhostPunishR/RavenCore/pull/4)).
- La lecture des entiers big-endian ne dépend plus de l'ordre d'évaluation du compilateur : avec MSVC, elle pouvait rendre tous les états illisibles ([#5](https://github.com/GhostPunishR/RavenCore/pull/5)).
- Les cœurs Libretro n'exportent plus que les fonctions `retro_*`. Avant, deux cœurs chargés dans le même frontend pouvaient lier les symboles C++ l'un de l'autre ([#5](https://github.com/GhostPunishR/RavenCore/pull/5)).
- Les avertissements stricts (`-Wconversion`, `/W4`…) ne s'imposent plus aux projets qui utilisent les cœurs ([#5](https://github.com/GhostPunishR/RavenCore/pull/5)).
- Windows : les tests des moteurs disposent d'une pile de 16 Mio, car la pile par défaut de 1 Mio débordait ([#6](https://github.com/GhostPunishR/RavenCore/pull/6)).
- Cibles 32 bits (armeabi-v7a, x86) : la lecture de la mémoire des succès ne produit plus d'avertissements de conversion ([#6](https://github.com/GhostPunishR/RavenCore/pull/6)).
- MSVC : les tests Libretro sont compilés en C++20 ([#6](https://github.com/GhostPunishR/RavenCore/pull/6)).
- Métadonnées du cœur Libretro Game Boy Color corrigées.

### Performances

Ces gains ont été mesurés sur Linux x86-64, en gardant la meilleure de 7 séries ([#8](https://github.com/GhostPunishR/RavenCore/pull/8)).

| Cas | Avant | Après |
| --- | --- | --- |
| Taille d'un état GB/GBC | 268 ko | 176 ko |
| Sauvegarde d'un état GB/GBC | 170 µs | 60 µs |
| Chargement d'un état GB/GBC | 85 µs | 45 µs |
| Chargement d'un état GBA (ROM de 32 Mio) | 17,3 ms | 88 µs |
| API C : `state_size` puis `save_state` | 354 µs | 65 à 90 µs |

Voici l'origine de ces gains :

- Les entiers d'un état sont écrits et vérifiés en une seule fois, et non plus octet par octet.
- Les images de l'écran GB/GBC sont stockées sur 16 bits par pixel.
- La ROM GBA n'est analysée qu'au chargement, et non plus à chaque reset ou chargement d'état.
- L'API C ne sérialise plus deux fois.
- Libretro ne recopie la batterie dans `SAVE_RAM` que si le jeu l'a modifiée, et non plus à chaque frame.

### Compatibilité des états instantanés

- **GB/GBC : format 11.** Les états au format 10 se rechargent toujours. Un état au format 11 ne se recharge pas dans une version antérieure ([#8](https://github.com/GhostPunishR/RavenCore/pull/8)).
- **GBA : format 11.** Il inclut désormais l'audio. Les états GBA au format 10 sont refusés, mais les sauvegardes batterie restent utilisables ([#1](https://github.com/GhostPunishR/RavenCore/pull/1)).
- **API C : version 0.** C'est une préversion : son ABI n'est pas encore stabilisée.

### Limites connues

- RetroAchievements n'est pas activé dans les adaptateurs Libretro.
- GBA reste expérimental : la compatibilité et les performances sont encore limitées.
- Le sens de l'inclinaison MBC7 découle de la physique de l'accéléromètre, mais il n'a pas été vérifié en jeu.
- La vibration est échantillonnée une fois par frame : les impulsions plus courtes ne sont pas reproduites.
- Les fichiers Libretro produits par la CI ne fonctionnent que sur Linux x86-64. Ils ne sont pas distribués par le téléchargeur officiel de RetroArch.
