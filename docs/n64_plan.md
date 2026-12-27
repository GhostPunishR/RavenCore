# Cœur Nintendo 64 : plan

Ce document décrit le cœur Nintendo 64 de RavenCore (`cores/n64/`) : ses règles de travail, son organisation, ce qui fonctionne, ce qui manque et comment il est vérifié. Le cœur est en construction. Son cœur Libretro, RavenN64, sert à l'essayer et n'est pas publié ; il n'a pas encore d'API C. Il s'essaie dans RetroArch et, sur décision du propriétaire, il entre dans RavenEmu Android, comme les autres cœurs. **Un seul jeu du commerce y a été essayé**, sur ses premières minutes ; le reste des essais tient à des ROMs du domaine public.

## Règles de travail

Le code est écrit pour RavenCore, comme les autres cœurs ([CONTRIBUTING.md](../CONTRIBUTING.md), règle 4) :

- **Aucun code, aucune table et aucune donnée d'un autre émulateur** ni d'une suite de tests.
- **Aucune ROM de la PIF, aucun BIOS** : le démarrage direct reproduit leur effet, puis exécute le programme de démarrage (IPL3) contenu dans la cartouche du joueur.
- **Pas de documentation confidentielle** : les manuels du kit de développement de Nintendo ne servent pas de source.

| Source | Ce qu'elle donne |
| --- | --- |
| [n64docs](https://n64.readthedocs.io/) | Carte mémoire, registres du RCP, PIF, démarrage |
| Architecture MIPS III, telle que publiée | Instructions, exceptions, TLB |
| Documentation publique du RDP : celle de [libdragon](https://github.com/DragonMinded/libdragon), les commentaires des macros et des ROMs de Peter Lemon | Commandes, formats de textures, combineur, mélange, profondeur |
| Documentation publique de libdragon sur le bus des manettes, commentaires de sa ROM d'essai des sauvegardes, listes de jeux publiées par des joueurs | Commandes des manettes, de leurs accessoires et des puces de sauvegarde ; jeux dont l'EEPROM fait 16 Kbit |
| [EnHacklopedia](https://doc.kodewerx.org/hacking_n64.html) | Types des codes GameShark |
| [Documentation de RetroAchievements](https://docs.retroachievements.org/) | Mémoire que lisent les succès, et dans quel ordre d'octets |
| Relevés d'échanges entre console et accessoires : [consoleprotocols](https://sites.google.com/site/consoleprotocols/home/nintendo-joy-bus-documentation/n64-specific/voice-recognition-unit), notes de [Zoinkity](https://pastebin.com/u/Zoinkity) | Protocole de l'appareil à commande vocale (VRU) |
| [Wiki 64dd de LuigiBlood](https://github.com/LuigiBlood/64dd/wiki) | Registres et commandes du lecteur 64DD, géométrie des disques, formats d'image, démarrage |
| Résultats de tests mesurés sur console (n64-systemtest, nemu64-test) | Cas limites : masques des registres, arrondis, copies mal alignées. La règle en est déduite et réécrite ; ni leur code ni leurs données n'entrent dans le dépôt |

## Organisation

L'espace de noms est `ravenemu::n64`, la cible CMake `n64_raven_core`. Les dossiers portent les mêmes noms que dans les autres cœurs.

| Dossier | Contenu |
| --- | --- |
| `cpu/` | VR4300 : entiers (`integer_unit`), accès mémoire (`memory_unit`), registres système (`system_control`), TLB (`tlb`), flottants (`float_unit`, avec `ravenemu/float_arithmetic.hpp` du code commun), décodage et boucle (`interpreter`), boucle courte pour les instructions les plus courantes (`quick_run`), exceptions (`cpu`) |
| `memory/` | RDRAM et ses registres, bus physique ; blocs dont un tracé en cours se sert encore (`drawing_claims`) |
| `machine/` | Assemblage, ordonnanceur, démarrage direct, états instantanés (`machine_state`) |
| `interrupts/` | Interface MIPS du RCP (MI) et lignes d'interruption du processeur |
| `cartridge/` | Image de la cartouche dans ses trois ordres d'octets, en-tête, circuit de démarrage (CIC) ; sauvegardes (`save_data`), choix de la puce (`save_type`), EEPROM (`eeprom`), SRAM et FlashRAM (`save_memory`, `flash`), horloge (`real_time_clock`) |
| `cheats/` | Codes GameShark |
| `disk/` | Lecteur 64DD : registres et commandes (`disk_drive`), transferts par secteurs (`buffer_manager`), horloge (`drive_clock`), image d'un disque (`disk`), sa géométrie (`disk_geometry`), mémoire du lecteur (`drive_firmware`) |
| `dma/` | Interface périphérique (PI) : bus et copies de la cartouche et du 64DD |
| `serial/` | Interface série (SI), RAM de la PIF (`peripheral_chip`), prises des manettes et leurs accessoires (`controller_port`), format du Controller Pak (`controller_pak`), Transfer Pak (`transfer_pak`), appareil à commande vocale (`voice_unit`) |
| `voice/` | Reconnaissance vocale : analyse du son (`speech_analyzer`, `speech_recorder`, `heard_speech`), sons de la parole (`phone`), prononciation des mots américains et japonais (`sound_codes`, `kana`) et de quoi les lire à l'écran (`spelling`), choix du mot (`word_matcher`) |
| `input/` | État d'une manette |
| `ppu/` | Interface vidéo (VI) ; registres du RDP et commandes lues d'avance (`display_processor`, `command_queue`) ; tracés sur d'autres fils (`drawing_threads`) et où ils doivent s'attendre (`drawing_partition`) |
| `ppu/raster/` | Tracé du RDP : commandes (`command_processor`, `command_decoder`), leur durée et les zones qu'elles touchent (`drawing_forecast`), réglages (`render_modes`, `render_state`, `tile`), bords et couverture (`primitive`, `edge_walker`), assemblage (`rasterizer`), textures (`texture_memory`, `texel_reader`, `texture_coordinates`, `texture_unit`), combineur (`color_combiner`), profondeur (`depth_unit`, `depth_format`), mélange (`blender`), bruit (`point_noise`), image en mémoire (`color_image`), copie (`copy_painter`) |
| `apu/` | Interface audio (AI) et sortie à 48 000 Hz (`audio_output`) |
| `rsp/` | RSP : mémoires, registres et DMA (`signal_processor`), unité scalaire (`scalar_unit`), unité vectorielle (`vector_unit` et ses opérations par famille : `vector_multiply`, `vector_arithmetic`, `vector_select`, `vector_divide`, `vector_memory`), huit voies calculées ensemble sur l'hôte (`lane_vector`) |

Quelques choix :

- **Temps en cycles du VR4300** (93,75 MHz). L'ordonnanceur tient une date par événement ; le processeur s'exécute jusqu'à la plus proche.
- **Mémoires dans l'ordre d'octets de la console** (gros-boutiste). Une copie DMA est une copie d'octets ; le processeur convertit à la lecture.
- **Flottants exacts sans toucher au mode d'arrondi de l'hôte** : l'opération se fait au plus près, son erreur exacte est retrouvée, et l'arrondi demandé s'en déduit. Le résultat est le même sur tous les compilateurs. La compilation interdit donc les multiplications-additions fusionnées (`-ffp-contract=off`).
- **RSP par tranches de 128 instructions**, une par cycle du RCP, placées par l'ordonnanceur entre celles du processeur. Le déroulement est le même à chaque exécution.
- **Accumulateur du RSP en trois tiers de 16 bits**, comme le lit `VSAR`. Une opération sur huit voies devient quelques instructions vectorielles de l'hôte (SSE2 ou NEON), écrites avec les vecteurs de GCC et de Clang ; les autres compilateurs prennent une boucle qui donne les mêmes résultats.
- **Table des inverses du RSP calculée à la compilation**, d'après sa définition (1/x et 1/√x) : aucune table n'est recopiée.
- **RDP par lots de 64 points.** Les points d'une même primitive traversent ensemble chaque étape : bords et couverture, profondeur, texture, combineur, mélange, écriture. Un point caché sort du lot avant la texture. Chaque étape est une boucle simple, que le compilateur vectorise. Les réglages (équation du combineur, mode de mélange) sont décodés une fois par lot, pas par point.
- **Effacer et copier ont leur propre chemin** : le remplissage écrit des mots entiers.
- **Listes du RDP par tranches de 20 000 cycles du RCP**, placées par l'ordonnanceur. L'interruption de fin arrive quand la durée estimée du tracé est écoulée. Comme la console, le RDP lit jusqu'à 240 octets de commandes d'avance.
- **Tracés du RDP sur un ou deux autres fils**, deux si l'hôte a au moins quatre cœurs. La durée d'un tracé et les zones qu'il touche se déduisent de sa commande seule : la machine continue sans attendre ses points. Chaque bloc de 256 octets de la RDRAM retient le dernier tracé qui l'écrit et le dernier qui s'en sert ; le processeur, le RSP, les DMA et l'affichage n'attendent que celui-là. À deux, chaque fil exécute toutes les commandes mais ne trace qu'une ligne sur deux. Ils se retrouvent quand une texture est prise dans l'image ou quand l'image change ; un seul trace les figures dont les lignes se mêlent. Le résultat est le même, octet pour octet, avec zéro, un ou deux fils.
- **Bruit du RDP propre à chaque point** : il dépend de sa place et du numéro de la figure, pas de l'ordre des tracés.
- **Boucles d'attente sautées.** Quand le processeur tourne dans une boucle vide jusqu'à la prochaine interruption, l'horloge avance d'un coup.
- **Programmes du RSP décodés une fois**, à l'écriture de l'IMEM. Un jeu change rarement de programme, et exécute le même des milliers de fois par trame.

- **Son à cadence fixe.** Chaque jeu choisit sa cadence et peut en changer ; la sortie est toujours à 48 000 Hz, silences compris. Chaque échantillon de sortie a sa date sur l'horloge de la console et se calcule entre ses quatre voisins, en entiers : le résultat ne dépend pas de l'hôte. Deux tampons qui se suivent se raccordent sans couture.
- **États instantanés décrits une seule fois.** Chaque composant a une fonction `serialize`, qui sert à écrire et à relire, avec l'archive commune aux cœurs (`cores/common/`). Une valeur qui servira d'indice, de borne ou de date est vérifiée : un état abîmé est refusé. Le format commence par « RVNS », sa version (3), la console et l'empreinte de la ROM ; celles du disque 64DD et des cartouches Game Boy suivent. Il ne contient aucune taille propre à la plateforme.

## Sauvegardes

Toutes les sauvegardes tiennent dans un seul bloc de 264 224 octets (`SaveData`), dans l'ordre des octets de la console. RavenN64 le donne au frontend comme sauvegarde de la cartouche.

| Position | Taille | Contenu |
| ---: | ---: | --- |
| 0 | 2 Kio | EEPROM ; une puce de 4 Kbit n'en occupe que le premier quart |
| 2 Kio | 4 × 32 Kio | Controller Paks des quatre manettes, déjà formatés dans une sauvegarde neuve |
| 130 Kio | 128 Kio | SRAM (jusqu'à quatre bancs de 32 Kio) ou FlashRAM |
| 258 Kio | 32 octets | Horloge de la cartouche : ses réglages, puis son écart avec l'heure de l'appareil, en secondes |

Rien dans la ROM d'un jeu du commerce ne dit quelle puce porte sa cartouche :

- **SRAM ou FlashRAM** : la façon dont le jeu lui parle le dit. Une commande de FlashRAM ou une copie de données décide ; avant cela, la puce se lit comme une SRAM.
- **EEPROM** : elle a 4 Kbit, sauf pour les jeux d'une courte liste (`save_type.cpp`), qui en demandent 16.
- **Jeux amateurs** : leur en-tête peut le dire, selon la convention « ED ».

Une option permet de choisir la puce si cette détection se trompe.

D'autres sauvegardes sont à part :

- **Cartouches Game Boy** des Transfer Paks : un fichier par cartouche, au format de RavenGBC.
- **Disque 64DD joué seul** : la partie du disque que le jeu écrit suit le bloc ci-dessus, dans le même fichier.
- **Disque 64DD et cartouche** : cette partie a son propre fichier `.ram`.

## Accessoires et codes

| Sujet | Ce que fait RavenCore |
| --- | --- |
| Transfer Pak | Jusqu'à quatre cartouches Game Boy, celles du cœur GB/GBC (`gbc::GamePak`), avec leurs contrôleurs, sauvegardes et horloges. Dans RavenN64, elles se chargent avec le jeu, par « Charger un contenu » : le sous-système dit combien |
| Horloge de cartouche | Celle de « Dōbutsu no Mori » (le premier Animal Forest) et des jeux amateurs qui la demandent. Elle suit l'heure de l'appareil ; le jeu peut la régler ou l'arrêter |
| Codes GameShark | Écritures de 8 et 16 bits, conditions, répétitions, bouton de l'appareil (L3), écritures d'avant le démarrage. Ils s'exécutent une fois par trame |
| RetroAchievements | La mémoire centrale entière, dans l'ordre d'octets que lisent les succès déjà écrits |

### Micro à commande vocale (VRU)

« Hey You, Pikachu! » et « Densha de Go! 64 » parlent à un appareil branché dans la quatrième prise. Le jeu lui envoie un dictionnaire de sons, écoute, puis lit les cinq mots les plus proches et leur écart.

- **Protocole** : déduit de relevés publics d'échanges, dont les commandes, les états, les sommes de contrôle et la forme des résultats. Les échelles de niveau et d'écart de l'appareil ne sont pas publiées : RavenCore choisit les siennes d'après les valeurs relevées.
- **Reconnaissance** : écrite pour RavenCore. Chaque son attendu est décrit par ses fréquences (formants, bandes de bruit), et l'alignement le moins coûteux entre le mot et la voix décide, pour cinq tailles de bouche. Environ 6 ms par recherche, à la fin de la phrase.
- **Réglage** : fait en local avec des voix de synthèse, dont aucune n'est dans le dépôt. Sur des mots mis de côté, parmi 60 possibles, le bon mot est le premier dans environ 84 % des cas et parmi les cinq premiers dans environ 95 %. **Aucune voix humaine n'a été essayée.** Un mot hors du dictionnaire n'est pas toujours refusé.
- **Sans micro** : tenir R3, chercher le mot avec la croix, relâcher. Il est « dit » dès que le jeu écoute.

### 64DD

Une image `.ndd` (0x3DEC800 octets) ou rangée par pistes (0x435B0C0 octets) se joue seule ou avec une cartouche, qui démarre alors la première. Un seul disque à la fois.

- **Lecteur** : registres, commandes, horloge, lecture et écriture secteur par secteur par la mémoire tampon, interruption sur la ligne de la cartouche. Un secteur illisible l'est aussi ici, selon la région du disque.
- **Sans la mémoire du lecteur**, qui appartient à Nintendo et n'est pas dans le dépôt, RavenCore charge le programme du disque et le lance, comme elle. Un jeu qui se sert de sa police ou de ses sons ne les trouve pas.
- **Avec celle du joueur** (`64DD_IPL.bin` ou `Mupen64plus/IPL.n64` dans le dossier système, 4 Mio), la console démarre par elle, si elle est de la région du disque.
- **États instantanés** : ils gardent l'état du lecteur, pas le contenu du disque, qui reste ce que le jeu y a écrit en dernier.

Rien de cela n'a été essayé avec un vrai disque ni avec une vraie mémoire de lecteur : seulement avec un disque écrit par les tests. Ces points ne sont confirmés par aucune page publique consultée, et RavenCore les suppose :

| Point | Choix |
| --- | --- |
| Liste des pistes défectueuses | Rang de la piste dans sa bande, sur les deux faces |
| Face 1 | Numérotée de la dernière piste saine de la bande à la première |
| Ordre des deux blocs d'une piste | Inversé une piste sur deux, d'après le numéro du bloc |
| Région en mémoire au démarrage | Un octet derrière chaque vecteur d'exception |
| Durées | Rotation de 25 tours par seconde, déduite du débit annoncé de 1 Mo/s ; déplacement de la tête, moteur et commandes estimés |
| Jeu trop lent | Le secteur suivant attend ; sur console, il est perdu et le jeu recommence |

## Étapes

| Étape | Contenu | État |
| --- | --- | --- |
| 1. Fondations | VR4300, TLB, flottants, mémoire, interfaces du RCP, démarrage direct, image non accélérée, manettes | Fait |
| 2. RSP | Unité scalaire, unité vectorielle, synchronisation avec le processeur | Fait |
| 3. RDP | Rendu logiciel : rectangles, triangles, textures, combineur, mélange, profondeur | Fait |
| 4. Jeux | Sauvegardes (EEPROM, SRAM, FlashRAM, Controller Pak), Rumble Pak, son à cadence fixe, états instantanés, cœur Libretro d'essai ; Transfer Pak, horloge, micro, 64DD, codes GameShark et RetroAchievements | Fait ; reste à essayer avec des jeux |
| 5. Vitesse | Rendu sur d'autres fils, instructions décodées d'avance, boucles d'attente sautées ; mesures sur téléphone, puis recompilation dynamique si nécessaire | En cours : reste à mesurer sur un téléphone |

**La vitesse est le principal risque.** Une Nintendo 64 demande bien plus de calcul qu'un DS : un processeur à 93,75 MHz, un processeur vectoriel et un rendu 3D texturé. Un interpréteur et un rendu logiciel peuvent ne pas suffire sur un téléphone. Une trame dure 16,7 ms (20 ms en version européenne).

Le premier essai sur un téléphone, avant l'étape 5, l'a confirmé : le jeu tournait en dessous de sa vitesse et le son craquait. Durée d'une trame de ce jeu (version européenne, 20 ms disponibles) sur la machine de développement (x86-64, quatre cœurs), les trames espacées comme à l'écran :

| Scène | Avant, moyenne | Avant, 95 % des trames sous | Après, moyenne | Après, 95 % des trames sous |
| --- | ---: | ---: | ---: | ---: |
| 1 | 19,6 ms | 44,3 ms | 8,3 ms | 17,8 ms |
| 2 | 9,8 ms | 11,8 ms | 2,4 ms | 3,2 ms |
| 3 | 14,1 ms | 19,9 ms | 3,4 ms | 4,8 ms |
| 5 | 17,8 ms | 33,8 ms | 8,7 ms | 19,1 ms |
| 7 | 14,2 ms | 27,3 ms | 5,8 ms | 15,9 ms |
| 11 | 12,1 ms | 21,8 ms | 4,0 ms | 11,4 ms |
| 13 | 17,4 ms | 30,9 ms | 7,6 ms | 13,4 ms |
| 14 | 15,0 ms | 28,6 ms | 6,2 ms | 14,7 ms |
| **Moyenne** | **15,0 ms** | | **5,8 ms** | |

Un jeu ne dessine pas à chaque trame : celles où il dessine coûtent bien plus que les autres. Le gain n'a pas encore été mesuré sur un téléphone.

Les deux tableaux suivants datent d'avant l'étape 5. Le processeur seul prenait alors de 5 à 10 ms par trame. Le RSP en ajoutait environ 6 s'il ne s'arrêtait jamais, sur un mélange d'instructions de toutes les familles :

| Instructions du RSP | Clang, ns par instruction | GCC |
| --- | ---: | ---: |
| Scalaires | 3,1 | 4,4 |
| Produits | 8,6 | 12,9 |
| Sommes et logique | 6,0 | 7,2 |
| Comparaisons et bornes | 6,7 | 8,2 |
| Accès vectoriels | 6,1 | 8,4 |
| Mélange | 5,9 | 8,1 |

Le RDP coûte selon la surface tracée. Une image de 320 × 240 compte 76 800 points, et une scène en trace couramment plusieurs fois autant :

| Tracé du RDP | Clang, ns par point |
| --- | ---: |
| Grand triangle, texture sans filtre | 34 |
| Grand triangle, filtre, perspective et profondeur | 55 |
| Le même en deux cycles, avec lissage des bords et brouillard | 68 |
| Le même en deux cycles, translucide | 67 |
| Petits triangles de 21 points, un cycle | 91 |
| Petits triangles de 21 points, deux cycles | 109 |

Effacer l'image et la profondeur prend 22 µs. Trois couches de points filtrés sur tout l'écran coûtent donc de 13 à 16 ms : une trame entière à 60 images/s, avant le processeur et le RSP. C'est pourquoi le tracé va sur d'autres fils.

## Limites connues

- **Temps** : chaque instruction coûte 2 cycles. Les caches, les attentes de la mémoire et la durée propre à chaque instruction ne sont pas émulés ; les ROMs qui comptent les instructions par trame échouent.
- **Caches** : les instructions `CACHE` sont acceptées sans effet. Un programme qui relit exprès une donnée périmée verrait la nouvelle.
- **Image** : la mémoire d'image est montrée point pour point, à sa résolution, sans l'agrandissement ni les filtres de la VI. Le tramage du RDP reste donc visible, et la dernière colonne aussi : un jeu dont le fondu s'arrête un point avant le bord y laisse une ligne claire. D'après n64brew, la VI laisse noirs quelques points au début de chaque ligne, sans dire combien ; pour la fin de ligne, rien n'est confirmé.
- **Processeur** : l'ordre des octets inversé (Status.RE) et quelques détails du mode utilisateur manquent.
- **RCP** : le mode de répétition de la MI manque.
- **Sauvegardes** : écrire dans une EEPROM ou une FlashRAM, et effacer celle-ci, ne prend aucun temps. La FlashRAM est toujours une MX29L1100. Ses bits d'état et la commande qui efface toute la puce viennent de connaissances générales : aucune source publique consultée ne les donne. La liste des jeux à EEPROM de 16 Kbit vient de listes de joueurs, et peut être incomplète. Les fichiers de sauvegarde d'autres programmes ne sont pas convertis.
- **64DD** : pas d'échange de disque en jeu, pas de mise en veille automatique, pas d'images `.d64` ; les commandes de calibrage n'ont pas d'effet. Voir aussi les suppositions ci-dessus.
- **Micro** : la qualité avec une vraie voix est inconnue. Le jeu japonais lit des kanas, dont les sons viennent des mêmes descriptions que l'anglais.
- **Codes GameShark** : les codes chiffrés ne sont pas déchiffrés. Les lignes qui règlent l'appareil lui-même sont acceptées, sans effet.
- **Temps du RSP** : une instruction par cycle. La console en exécute parfois deux à la fois (une scalaire et une vectorielle) et attend quand un résultat n'est pas prêt ; rien de cela n'est émulé. Ses copies DMA sont immédiates : le programme du RSP voit leurs adresses avancer à une vitesse estimée, le processeur les voit finies. Le processeur peut voir les écritures du RSP avec une tranche de retard.
- **Codes vectoriels inutilisés du RSP** (`0x1C`, `0x1E`, `0x1F`, `0x3C` à `0x3F`) : deux jeux de mesures publics se contredisent sur ce qu'ils laissent dans l'accumulateur. RavenCore suit nemu64-test, qui isole l'instruction de la multiplication précédente : la somme des deux opérandes, et rien pour `0x3F`.
- **Temps du RDP** : la durée d'un tracé est estimée d'après ses points, sans les attentes de la mémoire. Un programme qui réécrit une liste que le RDP lit encore dépend de cette durée : `HelloWorldRDP` y perd des lettres. Les compteurs de mesure du RDP rendent zéro.
- **RDP, règles simplifiées** : le mode de profondeur des surfaces qui s'interpénètrent est traité comme celui des surfaces opaques ; la tolérance entre deux profondeurs proches est une déduction de RavenCore, à comparer à une console ; l'incrustation par couleur (chroma key) est simplifiée ; le bruit vient d'un générateur propre à RavenCore ; après un point caché, « la couleur du point précédent » est celle du dernier point visible.
- **Bits cachés de la RDRAM** : le RDP les tient à jour, mais une écriture du processeur ou une copie DMA ne les change pas.

## Vérifications

**Dans le dépôt** : vingt-deux exécutables de test, sur des programmes MIPS et des cartouches écrits dans les tests, sans aucune ROM : `n64_raven_cpu`, `n64_raven_tlb`, `n64_raven_float`, `n64_raven_memory`, `n64_raven_machine`, pour le RSP `n64_raven_signal`, `n64_raven_vector` et `n64_raven_vector_memory`, et pour le RDP `n64_raven_display` (registres et listes), `n64_raven_raster` (bords, couverture, profondeur, mélange) et `n64_raven_texture` (textures, combineur, copie). `n64_raven_save` couvre la SRAM, la FlashRAM et le choix de la puce, `n64_raven_accessory` l'EEPROM et les accessoires des manettes, `n64_raven_audio` la sortie du son, `n64_raven_state` les états instantanés, `n64_raven_cheat` les codes GameShark, `n64_raven_clock` l'horloge, `n64_raven_transfer_pak` le Transfer Pak, `n64_raven_voice` la reconnaissance vocale, `n64_raven_voice_unit` le protocole du micro, `n64_raven_disk` les images de disque et `n64_raven_disk_drive` le lecteur. `libretro_smoke_n64` joue une cartouche écrite pour lui par la seule interface Libretro ; `libretro_smoke_n64_transfer`, `_voice` et `_disk` font de même avec des cartouches Game Boy, un micro et un disque. Leurs valeurs attendues sont calculées à la main d'après les règles de la console.

**En local**, hors du dépôt et de la CI :

- **Un jeu du commerce** (3D, version européenne), par une manette scriptée : introduction, menus, dialogues, déplacements en intérieur et en extérieur, menu de pause, sauvegarde rechargée après extinction, puis 14 600 trames d'appuis au hasard. Ni plantage ni image cassée ; le son n'a ni saut ni saturation. Par le cœur Libretro : un état relu redonne la même suite, et deux codes GameShark ont l'effet attendu. Sa vitesse est à l'étape 5. Quatorze scènes de 150 trames et deux démarrages donnent les mêmes images, le même son et les mêmes états avant et après les optimisations, au bruit du RDP près.
- **Flottants** : 512 000 additions, produits, quotients et racines, dans les quatre arrondis, comparés à un calcul exact en fractions. Aucun écart, avec GCC comme avec Clang.
- **Entrées au hasard** : code, registres et images de cartouche aléatoires sous ASan et UBSan. Aucune erreur.
- **RSP, deux écritures comparées** : une première version, voie par voie, et la version actuelle exécutent les mêmes 24 200 programmes tirés au hasard. Registres, drapeaux, accumulateur et DMEM sont identiques, avec Clang, GCC, en 32 bits et sans les vecteurs de l'hôte.
- **RSP, tests éprouvés** : 74 erreurs introduites une à une dans une copie du code. Les tests du dépôt les attrapent toutes.
- **RDP, optimisation prouvée** : 20 000 listes de commandes tirées au hasard donnent la même mémoire, octet pour octet, avant et après l'optimisation. 10 000 d'entre elles donnent le même résultat avec Clang, GCC, en 32 bits et sans les vecteurs de l'hôte, et 2 500 autres passent sous ASan et UBSan sans erreur.
- **RDP, tests éprouvés** : 116 erreurs introduites une à une dans une copie du code. Les tests du dépôt en attrapent 114 ; les deux autres ne changent aucun résultat.
- **Sauvegardes** : la ROM d'essai de libdragon (domaine public) reconnaît l'EEPROM de 4 et de 16 Kbit, la SRAM et ses bancs, la FlashRAM et son modèle, et l'absence de puce, selon le réglage choisi.
- **États instantanés abîmés au hasard**, chargés puis joués sous ASan et UBSan : 765 chargés, 315 refusés. Aucune erreur. Écrire un état de 9,7 Mo prend environ 3 ms et le relire 7 ms sur la machine de développement.
- **Sauvegardes, son et états, tests éprouvés** : 98 erreurs introduites une à une dans une copie du code. Les tests du dépôt les attrapent toutes.
- **Même image qu'avant l'étape 4** pour 382 ROMs de Peter Lemon, 30 trames chacune, et même vitesse.
- **Mêmes états instantanés** octet pour octet entre un programme de 32 bits (GCC) et un de 64 bits (Clang), sur neuf ROMs.
- **ROMs de Peter Lemon** (domaine public) : 122 ROMs des dossiers `HelloWorld`, `CPUTest` et `FrameBuffer`, 30 trames chacune, comparées aux images publiées avec elles, au cadrage vertical près. **94 donnent la même image.** Les 28 autres :

| ROMs | Raison |
| ---: | --- |
| 14 | Exceptions : la ROM attend `0x241000E0` dans Status, sans doute la valeur que laisse la cartouche de développement de son auteur ; après la PIF, Status vaut `0x34000000`. Toutes les autres vérifications passent |
| 4 | Attendent `Count` plus de 30 trames. Menées à 400 trames, l'une est identique, une autre diffère par Status comme ci-dessus ; les deux dernières affichent « PASS » partout, avec des compteurs ou un Cause de départ différents |
| 1 | Copie mal alignée : seule la valeur de départ d'un registre de la PI diffère |
| 2 | Image de 16 bits : l'image publiée est réduite à quelques niveaux de couleur ; les points affichés sont ceux de la ROM |
| 2 | `HelloWorldRDP` : réécrit sa liste pendant que le RDP la lit (voir les limites) ; des lettres manquent. En 32 bits, l'image publiée a aussi le fond de la version 16 bits |
| 5 | Pas d'image publiée, ou illisible : les deux divisions affichent « PASS » partout, les deux mesures de temps échouent (voir les limites), et la liste des registres système ne diffère que par Status |

- **ROMs de Peter Lemon pour le RSP** : 56 ROMs du dossier `RSPTest`, 60 trames chacune. **39 donnent la même image.** Les 17 autres :

| ROMs | Raison |
| ---: | --- |
| 11 | « PASS » partout ; l'image publiée répète une rangée de points ou décale l'en-tête |
| 6 | Codes vectoriels inutilisés : seul l'accumulateur diffère (voir les limites) |

- **ROMs de Peter Lemon pour le RDP** : 129 ROMs des dossiers `RDP` et `RDPTest`, 30 trames chacune. **73 donnent la même image**, à l'échelle, au cadrage vertical et à l'instant près. Les 56 autres :

| ROMs | Raison |
| ---: | --- |
| 44 | `Cycle1Texture*` : l'image publiée montre la texture multipliée par elle-même, alors que la ROM demande la texture seule. Ce seul réglage changé dans une copie des ROMs, les 44 images sont identiques |
| 2 | `ShadeTriangle` : cinq pentes de couleur ont changé depuis l'image publiée. En 16 bits, une copie de la ROM avec les anciennes pentes donne la même image ; en 32 bits, l'image publiée est celle de la version 16 bits |
| 2 | L'image publiée a le fond d'une autre version (`SetPrimColor` en 32 bits, `RotateFillLine` en 16 bits). `SetPrimColor` est identique une fois ce fond remplacé |
| 6 | Triangles et cubes en rotation : aucune trame n'est identique, la plus proche des 16 bits diffère de 185 à 695 points, sans explication certaine |
| 1 | `AlphaCompare` : 38 points dépendent du bruit, qui est aléatoire |
| 1 | `RDPModeInput` : image publiée prise après des appuis sur la manette |

- **Démonstrations du dossier `RSP`** : 13 ROMs, 40 trames chacune. **8 donnent la même image.** Les 5 autres :

| ROMs | Raison |
| ---: | --- |
| 1 | `FastZigZagQuantizationBlockDecode` : l'image publiée est celle d'avant la quantification. La nôtre est identique à celle de la ROM sœur `FastQuantizationBlockDecode`, qui décode les mêmes données |
| 2 | Images JPEG en gris (`…MultiBlock16BIT`) : l'image publiée diffère, mais le résultat suit à la précision de l'écran près un décodage exact des données contenues dans la ROM |
| 1 | Image JPEG en couleurs (`…MultiBlock16BITYUV`) : l'image s'affiche avec une autre teinte que l'image publiée. Une étape du combineur absente de la ROM en explique la plus grande part, pas tout |
| 1 | `RSPTrans3DRectangle` : 68 points, sans explication certaine |

Les images publiées sont celles de l'auteur des ROMs ; rien n'indique qu'elles viennent d'une console. Leurs réglages ont parfois changé depuis, comme ci-dessus.
