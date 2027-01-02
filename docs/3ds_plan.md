# Cœur Nintendo 3DS : plan

Ce document décrit le cœur Nintendo 3DS de RavenCore (`cores/n3ds/`) : ses règles de travail, son organisation, ce qui fonctionne, ce qui manque et comment il est vérifié. **De petits programmes amateurs y tournent, en texte, en 3D et avec du son ; aucun jeu n'a été essayé.** Il n'a pas d'API C. Son cœur Libretro d'essai, [Raven3DS](#lessayer), n'est pas publié.

## Règles de travail

Le code est écrit pour RavenCore, comme les autres cœurs ([CONTRIBUTING.md](../CONTRIBUTING.md), règle 4) :

- **Aucun code, aucune table et aucune donnée d'un autre émulateur** ni d'une suite de tests.
- **Aucune clé de console.** RavenCore n'en contient pas, n'en demande pas et ne déchiffre rien. Un jeu chiffré est refusé avec un message clair.
- **Aucun fichier système de Nintendo** : ni noyau, ni microprogramme, ni police partagée, ni archive de la console.
- **Pas de documentation confidentielle** : les manuels du kit de développement de Nintendo ne servent pas de source.

| Source | Ce qu'elle donne |
| --- | --- |
| [GBATEK](https://problemkaputt.de/gbatek.htm), partie 3DS | Processeur et flottants, carte mémoire, écrans, registres de l'image, formats de fichiers (3DSX, NCSD, NCCH, ExeFS, RomFS), réglages de la console |
| Architecture ARMv6K et VFPv2, telles que publiées | Instructions, accès exclusifs, arrondis |
| [libctru](https://github.com/devkitPro/libctru), la bibliothèque des programmes amateurs | Ce que les programmes attendent du noyau, des services et du processeur sonore : numéros, messages, mémoires partagées. Rien n'en est recopié |
| [citro3d](https://github.com/devkitPro/citro3d), la bibliothèque 3D des programmes amateurs | L'usage des registres du processeur graphique. Rien n'en est recopié |
| [3dbrew](https://www.3dbrew.org), l'encyclopédie publique du matériel et du système | Modules de code d'un jeu (`.cro`, `.crs`) et service qui les charge, droits de la mémoire montrée à deux adresses, brouillard linéaire, StreetPass, relance d'un programme par lui-même, numéros des pays, liaison infrarouge et Circle Pad Pro, commandes que libctru n'emploie pas |
| [Note de fincs](https://gist.github.com/fincs/543f7e1375815f495f10020a053f14e9), l'auteur de citro3d, sur les ombres du PICA200 | Ce que contient une carte d'ombre, ce que le tracé y écrit, le calcul de la pénombre, les coordonnées de lecture |
| [Liste des types de codes](https://gist.github.com/Nanquitas/d6c920a59c757cf7917c2bffa76de860) de CTRPluginFramework, un outil de triche pour vraie console | Le format des codes Action Replay 3DS |

## Fichiers acceptés

| Fichier | État |
| --- | --- |
| `.3dsx` (programmes amateurs), avec leur RomFS | Lu |
| `.3ds`, `.cci`, `.cxi` **déjà déchiffrés** | Lu : programme, code compressé, RomFS. Un jeu du commerce démarre, se joue et sauvegarde |
| Les mêmes, chiffrés | Refusés : « Jeu 3DS chiffré » |
| `.cia` | Refusé : format inconnu |

## Le noyau est réécrit, pas exécuté

La 3DS n'est pas une console où le jeu parle au matériel. Il tourne en mode utilisateur au-dessus d'un système, Horizon : un noyau, puis des services auxquels il envoie des messages. Deux voies sont possibles :

| Voie | Avantage | Prix |
| --- | --- | --- |
| Exécuter le système de Nintendo (LLE) | Fidèle par construction | Il faut ses fichiers et les clés de la console, et émuler tous ses processeurs |
| **Réécrire ses effets en C++ (HLE)** | Rien de Nintendo n'est nécessaire ; bien moins de travail par image | Chaque appel et chaque service est à écrire, et un détail inconnu peut bloquer un jeu |

RavenCore prend la seconde. Il n'émule donc que le mode utilisateur des processeurs ARM11 ; l'ARM9, la cryptographie et le démarrage n'existent pas.

## Organisation

L'espace de noms est `ravenemu::n3ds`, la cible CMake `n3ds_raven_core`. Les dossiers portent les mêmes noms que dans les autres cœurs.

| Dossier | Contenu |
| --- | --- |
| `cpu/` | Processeur ARM11 en mode utilisateur (`processor`), sur le CPU ARM commun (`cores/common/arm/`, ARMv6K) ; unité flottante VFP11 (`float_unit`) |
| `cpu/recompiler/` | Traduction du programme en code ARM64 : assembleur (`arm64_assembler`), instructions ARM et Thumb ramenées à une même forme (`instruction`), traduction d'un bloc (`block_compiler`, et `compile_alu`, `compile_media`, `compile_memory`, `compile_float`), registres flottants gardés (`float_cache`), mémoire du code (`code_memory`), recherche et enchaînement des blocs (`recompiler`) |
| `kernel/` | Noyau : ordonnanceur, attente et priorités (`kernel`), fils (`thread`), événements, mutex, sémaphores et minuteries (`synchronization`), poignées (`handle_table`), mémoire du programme (`process_memory`), appels système (`system_calls`), pages d'information lues par les programmes (`system_pages`), horloge (`clock`), codes de retour (`result`) |
| `modules/` | Modules de code qu'un jeu charge en route : lecture du fichier (`module_image`), adresses à corriger (`relocation`), chargement et liens (`module_loader`) |
| `services/` | Messages (`request`), gestionnaire « srv: » (`service_manager`) et services : « APT » (`applet_service`, `jump_commands`), « gsp::Gpu » (`graphics_service`), « hid:USER » (`input_service`), « fs:USER » (`file_service`, `archive`, `save_commands`, `path_argument`, `file_session`, `folder_session`), « cfg:u », « cfg:i » et « cfg:s » (`config_service`, `country_codes`), « ptm:u » et « ptm:sysm » (`power_service`), « ndm:u » (`network_daemon_service`), « err:f » (`error_service`), « dsp::DSP » (`sound_service`), « csnd:SND » (`direct_sound_service`), « mic:u » (`microphone_service`), « y2r:u » (`video_conversion_service`), « cam:u » (`camera_service`), « nfc:u » (`nfc_service`), « ps:ps » (`security_service`), « gsp::Lcd » (`backlight_service`), « ldr:ro » (`module_service`), « cecd:u » (`street_pass_service`) ; et ceux qui répondent qu'il n'y a ni réseau, ni ami, ni titre installé : « ac:u » et « ac:i » (`connection_service`), « frd:u » (`friends_service`), « act:u » (`account_service`), « boss:U » et « boss:P » (`background_download_service`), « news:u » et « news:s » (`news_service`), « ir:u » (`infrared_service`), « http:C » (`http_service`), « ssl:C » (`secure_connection_service`), « soc:U » (`socket_service`), « nwm::UDS » (`local_wireless_service`), « am:app » et ses variantes (`title_service`) |
| `memory/` | Mémoires physiques (`physical_memory`), pages et droits vus par le programme (`address_space`), pages libres (`page_allocator`) |
| `cartridge/` | Lecture des fichiers : `threedsx`, `ncsd`, `ncch`, `exefs`, `romfs`, code compressé (`code_compression`), accès borné au fichier (`file_view`), programme prêt à charger (`program`) |
| `ppu/` | Écrans (`display`), registres de l'image (`registers`), remplissage de mémoire (`memory_fill`), copies et conversions d'image (`image_transfer`, `pixel_format`, `tiling`), images de vidéo mises en couleurs (`yuv_converter`) ; processeur graphique PICA200 : listes de commandes (`graphics_processor`, `gpu_registers`) et travail accordé à chacune (`work_budget`) |
| `dma/` | Transferts ligne par ligne, avec un saut entre deux (`gapped_transfer`) |
| `ppu/geometry/` | Des sommets aux triangles : lecture (`vertex_loader`), programmes de sommets et de géométrie (`shader_unit`, `shader_instruction`, `shader_port`), assemblage (`primitive_assembler`), découpe (`clipper`), enchaînement (`geometry_pipeline`) |
| `ppu/raster/` | Des triangles aux pixels : ordre et mise à l'écran (`rasterizer`, `triangle`), réglages relevés dans les registres (`drawing_settings`), partage entre les fils (`drawing_batch`, `drawing_threads`), peinture (`painter`), textures (`texture_unit`, `texture_decoder`, `texture_cache`, `procedural_texture`), lumière (`fragment_lighting`), combineurs (`color_combiner`), brouillard (`fog`), profondeur, pochoir et mélange (`frame_buffer`), ombres portées (`shadow_map`) |
| `apu/` | Processeur sonore (`sound_processor`) et sa mémoire partagée (`sound_memory`), voix (`voice`), tampons joués (`sample_queue`), son compressé (`adpcm_decoder`), filtres (`voice_filter`) ; canaux que le matériel joue seul (`direct_channel`, `direct_mixer`) et leurs captures (`capture_unit`) |
| `applets/` | Petits programmes du système qu'un jeu lance par-dessus lui (`system_applet`) : clavier (`software_keyboard`, `keyboard_layout`), message d'erreur (`error_message`) et choix de Mii (`mii_selector`, `mii_data`) ; leur dessin (`canvas`, `message_box`, `button_bar`), leurs commandes (`applet_input`) et leurs mots (`applet_words`) |
| `cheats/` | Codes Action Replay 3DS sur la mémoire du programme (`action_replay`) ; leur lecture et leur exécution sont communes avec la DS (`ravenemu/action_replay.hpp`) |
| `font/` | Police dessinée pour RavenCore : traits de chaque caractère (`glyph_paths`), rendu à toute taille (`stroke_font`), et mise au format que le système prête aux programmes (`system_font`) |
| `storage/` | Fichiers modifiables : arborescence en mémoire (`file_tree`), sauvegarde, données supplémentaires et carte SD (`storage`), boîtes et messages de StreetPass (`street_pass_boxes`) |
| `input/` | Boutons, stick et stylet |
| `infrared/` | Circle Pad Pro (`circle_pad_pro`) ; messages reçus, rangés dans la mémoire du programme (`received_packets`) ; leur somme de contrôle (`crc8`) |
| `machine/` | Assemblage de la console, une image à la fois (`console`) ; message qu'un programme laisse à celui qu'il lance (`application_jump`) ; états instantanés (`console_state`) et objets qu'ils numérotent (`object_archive`) |

Quelques choix :

- **Temps en cycles du processeur** (268 111 856 Hz). Une instruction dure un cycle et un appel système 200 : ce sont des ordres de grandeur, pas des mesures. Une image dure 24 × 451 × 414 cycles, soit 59,83 images par seconde.
- **Deux processeurs en tranches alternées de 20 000 cycles** (75 µs), sur un seul fil de l'hôte : le premier est à l'application, le second au système et aux programmes qui le demandent. Le déroulement est le même à chaque exécution.
- **Programme recompilé sur les appareils ARM 64 bits.** Le cœur le traduit par blocs, au fur et à mesure, en code de l'appareil. Une instruction rare, un accès mal aligné ou une page absente reviennent à l'interpréteur, qui reste la référence : les deux passent par les mêmes états, à l'instruction près, et la même image sort des deux. Seul un code que le programme ne peut pas modifier est traduit. Les autres appareils interprètent.
- **Tracé partagé entre plusieurs fils de l'hôte.** Les triangles sont préparés dans l'ordre, par lots ; chaque fil prend ensuite une bande de huit lignes et y peint tout le lot. Quand un tracé relit ce qu'un autre vient de dessiner (image reprise comme texture, zones qui se recouvrent, sommets ou commandes écrasés), un nouveau lot commence, ou les triangles se peignent un à un. Ces règles ne dépendent pas du nombre de fils : l'image est la même avec un seul ou quatre.
- **Le code produit n'est jamais modifiable et exécutable à la fois.** Si le système refuse de l'exécuter, le cœur interprète.
- **Personne n'est prêt : l'horloge avance d'un coup** jusqu'à la prochaine échéance. Un programme qui attend la prochaine image ne coûte presque rien.
- **Réservations de `LDREX` perdues à chaque tranche** et à chaque changement de fil : l'autre processeur a pu écrire entre-temps.
- **Priorité héritée** : un fil qui tient un mutex prend l'urgence du plus pressé de ceux qui l'attendent.
- **Fichiers modifiables en mémoire, gardés par l'hôte.** Le cœur ne touche jamais au disque : il rend la sauvegarde en octets, et l'hôte la relit au lancement suivant. Un jeu ne voit que son arborescence, jamais les fichiers de l'appareil. La place est bornée : 32 Mio par sauvegarde, 128 Mio pour la carte SD.
- **Un état instantané se relit toujours dans une console neuve**, qui ne remplace l'ancienne qu'une fois l'état accepté en entier : un état refusé ne change rien à la partie. Les objets du noyau (fils, événements, sessions, fichiers ouverts…) y sont numérotés à leur première rencontre, et chaque lien cite un numéro. Des mémoires, seules les pages qui ne sont pas à zéro sont écrites. Chaque composant vérifie ses propres valeurs à la lecture : une file, un index ou un lien impossible fait refuser l'état.
- **Rien n'est cru sur parole.** Une adresse, une taille ou une poignée vient du programme, donc peut-être d'un fichier abîmé : chaque accès vérifie la page et ses droits. Une faute arrête le programme avec son motif, son fil et son instruction ; elle n'atteint pas l'hôte.
- **Ce que le cœur ne sait pas faire se voit** : service absent, commande inconnue ou réglage inconnu sont notés au journal, et le programme reçoit une erreur.
- **Le processeur graphique finit aussitôt.** Une liste de commandes est dessinée au moment où elle est envoyée, et son interruption suit. Un jeu ne voit donc pas le temps que son image aurait pris sur la console.
- **La console est seule, et le dit.** Les services d'internet, du jeu local à plusieurs, des amis, des téléchargements et de l'infrarouge répondent comme sur une console hors ligne : liste vide, pas connecté, rien reçu. Par infrarouge, seul le Circle Pad Pro répond. Aucun contenu téléchargé ni mise à jour n'est installé. Un jeu qui les consulte au démarrage continue ; aucune donnée ne sort de l'appareil.
- **Le clavier, les messages d'erreur et le choix de Mii sont les nôtres.** Sur la console, ce sont des programmes de Nintendo que le jeu lance. Le cœur les remplace par les siens, dessinés sur l'écran du bas dans la langue de la console. Le clavier suit les règles que le jeu fixe : longueur, chiffres permis, texte vide refusé, mot de passe caché, vérification par le jeu.
- **La police du système est la nôtre.** Celle de la console appartient à Nintendo. Un programme qui la demande en reçoit une autre, au même format, dont les caractères sont décrits par leurs traits dans RavenCore : latin accentué, cyrillique, ponctuation et quelques symboles. Les textes ont donc une autre allure, et une largeur un peu différente.
- **Le micro n'entend que du silence et les caméras voient noir.** Le son et les images arrivent à la cadence demandée, dans la mémoire du programme, sans jamais ouvrir le micro ni l'appareil photo du téléphone. Le lecteur de figurines cherche, sans rien trouver.
- **Le processeur sonore est réécrit, pas exécuté.** Sur la console, un jeu y charge un microprogramme de Nintendo, puis lui parle par une mémoire partagée. Le cœur accepte ce microprogramme sans le lire et fait son travail en C++, une trame de 160 échantillons à la fois (4,9 ms), à 32 728,5 Hz.
- **Travail borné par liste** : une liste abîmée peut demander des milliards de pixels. Au-delà de ce que la console traiterait largement en une image, le reste n'est pas dessiné.
- **Flottants exacts sans toucher au mode d'arrondi de l'hôte**, par le même calcul que le cœur Nintendo 64 (`ravenemu/float_arithmetic.hpp`).

## Étapes

| Étape | Contenu | État |
| --- | --- | --- |
| 1. Fondations | Processeur, flottants, mémoire, lecture des fichiers, noyau, premiers services, écrans par tampon d'image, commandes | Fait ; codes de retour à vérifier |
| 2. Services | Sauvegardes, données supplémentaires et carte SD ; réglages ; réseau, amis, micro et caméras, absents mais répondants ; clavier, message d'erreur et choix de Mii | Fait, sauf quelques commandes (voir les limites) |
| 3. Image | Processeur graphique PICA200 : listes de commandes, programmes de sommets et de géométrie, triangles, textures, lumière, ombres portées, combineurs, brouillard, transferts d'image | Fait, sauf le gaz |
| 4. Son | Service du son, vingt-quatre voix, tampons, filtres et mélange ; ancien service « csnd » ; puis effets | Fait, sauf les effets |
| 5. Libretro | Cœur d'essai, sauvegarde gardée sur l'appareil, états instantanés, codes de triche, mémoire du jeu pour RetroAchievements | Fait ; RetroAchievements n'a pas ouvert la 3DS |
| 6. Vitesse | Recompilation dynamique pour ARM64 ; tracé sur plusieurs fils ; puis, s'il le faut, tracé par le processeur graphique du téléphone | Recompilation et tracé sur plusieurs fils faits |

**La vitesse est le principal risque, et de loin.** Une 3DS a deux processeurs à 268 MHz et un processeur graphique programmable. L'interpréteur sert à écrire et à vérifier le cœur ; il ne suffira pas aux jeux sur un téléphone. L'étape 6 n'est donc pas un réglage final mais une partie du travail, comme les deux précédentes. Pour les processeurs, la recompilation y répond. Pour l'image, le tracé sur plusieurs fils y répond en partie ; un essai sur de vrais jeux et de vrais téléphones dira s'il suffit.

Mesures sur la machine de développement (x86-64, GCC), une image devant tenir en 16,7 ms :

| Programme | Durée d'une image |
| --- | ---: |
| Texte à l'écran, qui attend l'image suivante | 0,02 ms |
| Calcul sans pause sur un seul des deux processeurs (entiers, copies, flottants), interprété | 34 ms |

La recompilation ne tourne pas sur cette machine, qui n'est pas ARM. Le test `n3ds_raven_recompiler` donne la durée d'une instruction sur l'appareil où il tourne. Sur le serveur ARM64 de la CI, elle passe de 7,31 ns interprétée à 0,23 ns recompilée, soit trente-deux fois moins, sur un calcul en boucle. Un téléphone est plus lent que ce serveur, et aucun n'a servi de mesure.

Pour la 3D, sur les exemples publics de devkitPro, en images par seconde :

| Exemple | Un fil | Quatre fils |
| --- | ---: | ---: |
| Un triangle | 1 650 | 1 610 |
| Cube texturé | 1 030 | 1 190 |
| Théière éclairée, à contours | 256 | 503 |
| Relief par pixel | 225 | 476 |
| Formes 2D | 205 | 389 |
| Particules | 99 | 225 |
| 384 images 2D qui se recouvrent, plein écran | 29 | 64 |

Le nombre de fils suit l'hôte : la moitié de ses processeurs en plus de celui de la machine, trois au plus.

Le dernier exemple est le pire cas mesuré : chaque pixel y est redessiné de nombreuses fois. Son temps se répartit entre tous les maillons du tracé, sans point chaud à corriger seul.

Pour le processeur interprété, cela fait environ 7,6 ns par instruction. Un vrai jeu attend une partie du temps, mais il ajoute le second processeur et l'image, et un téléphone est plus lent que cette machine. Le son compte peu : 0,2 à 0,5 ms par image pour vingt-quatre voix, selon leur format et leurs filtres.

Dans le jeu du commerce essayé, sur la même machine, avec deux fils d'aide et les processeurs interprétés, une image entière prend, avant et après l'allègement du tracé :

| Scène | Avant | Après |
| --- | ---: | ---: |
| Saisie du nom | 15 ms | 6,5 ms |
| Ciel, vu du village | 14 ms | 7,7 ms |
| Intérieur d'une maison | 27 ms | 13 ms |
| Village | 45 ms | 20 ms |
| Dialogue dans le village | 50 ms | 22 ms |

Les deux dernières dépassent encore les 16,7 ms à tenir. Aucun téléphone n'a été mesuré.

L'allègement vient de quatre idées, sans rien changer aux images :

- **Seize à la fois.** Les sommets passent dans leur programme par seize, et les pixels se peignent par blocs de 4 × 4, l'ordre même de la mémoire de la console. Le compilateur en fait des calculs vectoriels, sur 16 bits autant que possible.
- **Rien d'inutile.** Un étage de combineur que rien ne lit, une lumière ou une composante dont le résultat ne sert pas, une couleur constante ou grise, un pavé de texture uni : chacun se reconnaît aux réglages et ne se calcule pas, ou une seule fois.
- **Même point de départ.** L'interpolation part toujours du même pixel de chaque ligne, pour que l'arrondi ne dépende pas du découpage.
- **Pas d'attente.** Les triangles déjà prêts partent vers les fils qui peignent dès que ceux-ci n'ont plus rien à faire.

Sur le fil de la machine, dans le village, les programmes de sommets prennent maintenant 40 % du temps, les pixels un quart et le processeur interprété un sixième. La suite serait de ne plus attendre la fin du tracé à chaque liste de commandes, ce qui demande de suivre ce que le programme relit entre-temps.

## L'essayer

Raven3DS (`ravenemu_n3ds_libretro`) est le cœur Libretro d'essai. Il n'entre pas dans les archives publiées : chaque exécution de la [CI](https://github.com/GhostPunishR/RavenCore/actions/workflows/ci.yml) le range dans les artefacts `ravenemu-n3ds-preview-*` (Linux, Windows, macOS, Android 64 et 32 bits). Son code est dans `libretro/src/n3ds/`.

| Fonction | Raven3DS |
| --- | --- |
| Fichiers | `.3dsx`, et `.3ds`, `.cci` ou `.cxi` déjà déchiffrés, lus au fur et à mesure et non chargés en entier |
| Image | Les deux écrans l'un sous l'autre, 400 × 480 ; ou, selon l'option, côte à côte (720 × 240), inversés, ou un seul |
| Son | Stéréo, à 32 728,5 Hz |
| Commandes | La croix, le stick gauche, A, B, X, Y, L, R, Start et Select ; le stylet par le pointeur, sur l'écran du bas |
| Circle Pad Pro | Branché, sauf si l'option l'enlève : le stick droit, ZL sur L2 et ZR sur R2. Seuls les jeux prévus pour lui s'en servent, souvent après un réglage dans leurs menus |
| Clavier du système | Au stylet ; ou la croix pour choisir une touche, A pour la presser, B pour effacer, X pour les majuscules, Y pour l'espace, L et R pour déplacer le curseur, Select pour changer de page, Start pour valider |
| Horloge | La date et l'heure de l'appareil, au lancement et à la reprise d'un état |
| Sauvegarde | Fichier `.srm` de 8 Mio : la sauvegarde, les données supplémentaires et les boîtes de StreetPass en occupent le début. **La carte SD n'est pas gardée** : elle est vide à chaque lancement |
| États instantanés | La console entière, sauvegarde et carte SD comprises. Un état n'est accepté que par le programme qui l'a créé, et par la même version du format. Le cœur annonce la taille du pire cas, 104 Mio pour un programme amateur, comme Libretro le demande ; ce qui sert vraiment pèse de 0,3 à 2,6 Mio sur les exemples publics, et le reste, à zéro, disparaît si le frontend compresse ses états |
| Arrêt du programme | S'il se termine ou commet une faute, un message le dit et la dernière image reste ; « Redémarrer » le relance. Un jeu qui se relance lui-même, pour revenir à son début, retrouve aussitôt une console neuve, avec sa sauvegarde et le message qu'il s'est laissé |
| Options | Disposition des écrans, langue et région de la console, processeurs recompilés ou interprétés, Circle Pad Pro |
| Codes de triche | Action Replay 3DS (Gateway, GateShark, Rosalina), depuis le menu de RetroArch ([détails](#codes-de-triche)) |
| RetroAchievements | **Pas encore possible** : le site n'a pas ouvert la 3DS. La mémoire du jeu est prête ([détails](#retroachievements)) |

### Codes de triche

Une entrée du menu compte une ou plusieurs lignes `XXXXXXXX YYYYYYYY`, séparées par des « + », des espaces ou des retours à la ligne. Les codes s'exécutent une fois par image, avant elle, sur les adresses que voit le programme.

| Type | Effet |
| --- | --- |
| `0`, `1`, `2` | Écrire 32, 16 ou 8 bits à l'adresse plus l'offset |
| `3` à `6` | Si Y est plus grand, plus petit, égal ou différent du mot de 32 bits |
| `7` à `A` | Les mêmes sur 16 bits, avec un masque |
| `B` | Lire un pointeur dans l'offset |
| `C0`, `D1` | Répéter Y fois ce qui les sépare |
| `D0`, `D2` | Fin d'une condition ; fin de tout, offset et donnée remis à zéro |
| `D3`, `DC` | Fixer l'offset, l'avancer |
| `D4` à `DB` | Calculer, écrire ou lire la donnée |
| `DD` | Si tous les boutons de Y sont tenus |
| `E` | Copier les octets qui suivent |

La liste des types est celle que publie CTRPluginFramework, un outil pour vraie console. Aucun code d'émulateur n'a servi. Ce qu'elle laisse dans l'ombre vient de 11 649 codes publics de la base Sharkive, lus et comptés hors du dépôt :
- `D2` remet l'offset à zéro, `D0` non : l'adresse qui suit un `D2` est entière 305 fois sur 306, celle qui suit un `D0` compte encore sur l'offset 84 fois sur 103 ;
- `C0` compte exactement Y passages, alors que la DS en fait un de plus : là où deux tableaux se suivent, c'est le plus souvent ce compte qui s'arrête à leur frontière ;
- une écriture n'a pas à être alignée : 2 311 écritures de 32 bits ne le sont pas ;
- les pages que le programme ne peut que lire s'écrivent aussi, car beaucoup de codes retouchent ses instructions. Le code recompilé suit.

Choix de RavenCore, faute de source :
- là où le programme n'a pas de mémoire, une lecture rend 0 et une écriture ne fait rien ;
- un code s'arrête après 2²⁰ étapes par image ;
- un état instantané garde ce que les codes ont écrit, pas les codes. Retirer un code ne défait pas ses écritures : pour un code qui retouche le programme, il faut redémarrer.

Les ajouts de CTRPluginFramework (seconds registres, calculs, tirages au hasard, programmes ARM) sont refusés avec un message : 23 des 11 649 codes s'en servent, et deux autres sont mal écrits.

### RetroAchievements

**Aucun succès ne peut se débloquer aujourd'hui.** RetroAchievements a un numéro pour la 3DS et sait calculer l'empreinte de ses jeux, mais la console y est inactive : aucun succès n'existe, et aucune carte mémoire n'est définie. Le cœur ne peut rien y changer.

De son côté, Raven3DS est prêt. Il donne à RetroArch la mémoire réservée aux applications, 64 Mio pour un programme amateur, à son adresse physique (`0x20000000`) et comme `SYSTEM_RAM`. C'est la mémoire même du jeu, sans copie. Elle garde son adresse après un redémarrage ou un état relu, comme sur RavenNDS. La recherche de codes de RetroArch s'en sert aussi ; seule une écriture du frontend dans les instructions du programme échapperait au code recompilé. Quand RetroAchievements fixera sa carte mémoire, il faudra s'y conformer.

## Limites connues

- **Un seul jeu du commerce essayé**, sur ses quatre premières minutes et sur ordinateur. D'autres s'arrêteraient sans doute au démarrage, sur une commande ou une réponse que les sources publiques ne décrivent pas.
- **Vitesse** : encore trop lente dans les scènes les plus chargées de ce jeu. Voir plus haut ce que coûte une image.
- **Mises à jour et contenus additionnels** : un jeu qui en cherche n'en trouve pas.
- **Modules de code** (« ldr:ro ») : chargés, liés et retirés d'après 3dbrew, puis par un jeu du commerce. La signature et les empreintes que la console vérifie sont acceptées sans contrôle. La console rend au jeu la fin d'un module qui ne sert plus ; ce cœur la garde. Plusieurs codes d'erreur sont déduits, faute de source.
- **3D** : le gaz (fumée, flammes) manque ; il est noté au journal et rien n'est dessiné à sa place. Ses calculs sont publics : le brevet [WO2008015780](https://patents.google.com/patent/WO2008015780A1/en) de DMP, le fabricant du PICA200, décrit les deux densités gardées par pixel, l'atténuation contre un objet solide, l'éclairage et la transparence, et ses réglages correspondent aux registres que nomment 3dbrew et citro3d. Il manque trois réponses, qu'un petit programme sur une vraie console donnerait :
  - quelle composante du pixel dessiné porte la densité ;
  - quelle composante porte la lumière du plan de l'écran, dans la seconde passe ;
  - dans quelle unité se compte l'écart de profondeur que règle `GPUREG_GAS_DELTAZ_DEPTH`.
- **Ombres portées** : le dessin de la carte suit la note de fincs. Sa lecture est en partie déduite, sans mesure sur console : la marge est retirée de la profondeur du pixel ; au-delà de l'obstacle la lumière est nulle, sinon c'est celle que garde la carte ; elle remplit les quatre composantes ; le filtre compare les quatre voisins, puis les mêle ; hors de la carte, la couleur du bord se lit comme un point de la carte.
- **Son** : les effets (écho, réverbération) et les envois vers eux manquent. Le son « surround » se joue en stéréo, les voies arrière avec celles de devant. L'interpolation la plus fine et la saturation douce de la console ne sont pas documentées : une courbe par quatre points et une borne franche les remplacent. Le processeur sonore annonce quinze zones de mémoire : un jeu n'a de place que pour autant, et seules les sept premières ont un sens connu.
- **Bruit de la texture procédurale** : le tirage de la console n'est pas documenté. Le motif suit l'amplitude et la fréquence demandées, mais son dessin diffère.
- **Petits programmes du système** : ceux que le cœur n'a pas (boutique, appareil photo, navigateur, réglage du Circle Pad Pro…) rendent la main aussitôt, sans rien changer. Le clavier ne propose ni japonais, ni mots suggérés. Le choix de Mii n'offre que celui du propriétaire, « Raven », au visage neutre ; ses numéros d'identité restent à vérifier. Avec l'option qui ne montre que l'écran du haut, ces programmes sont invisibles.
- **Ancien service sonore** (« csnd:SND ») : libctru et GBATEK ne sont pas d'accord sur le côté gauche et le côté droit d'un volume ; le cœur suit libctru. La commande qui joue un son en une seule demande n'est pas documentée : elle manque.
- **Services hors ligne** : quand le réseau manque, le code d'erreur de chaque service est construit sur le même modèle, sans avoir été relevé sur une console. L'état d'une partie locale et les événements du lecteur de figurines ne sont pas documentés par libctru : l'état reste nul, et les événements manquent.
- **StreetPass** (« cecd:u ») : le jeu prépare sa boîte et y range ses messages, gardés avec sa sauvegarde ; il ne croise jamais personne. Commandes et formats viennent de 3dbrew. Sont déduits, faute de source : les codes d'erreur, la version de la liste des boîtes, le sens des bits d'ouverture autres que lire et écrire, le choix d'un identifiant quand le jeu n'en donne pas, et la mise à jour de la liste, des descriptions et de l'index par la console elle-même. Les commandes `SetData` et `GetCecInfoBuffer`, trop peu décrites, manquent ; le journal les note.
- **Circle Pad Pro** (« ir:USER ») : la liaison, la mémoire partagée et les messages viennent de 3dbrew, les trois valeurs de l'état de la liaison de [ctru-rs](https://github.com/rust3ds/ctru-rs/pull/86), dont les auteurs l'ont essayée sur l'accessoire. Sont déduits, faute de source : les codes d'erreur, le rôle dans la liaison (zéro) et la valeur de « en cours de connexion » (un). L'accessoire répond du premier coup, alors que sur la console il faut souvent plusieurs essais ; sa pile est toujours pleine. Les demandes 3, 4 et 5, dont l'effet n'est pas connu, reçoivent leur réponse sans rien changer. Un message qui ne tient plus dans la file est perdu. Aucun jeu ne s'en est encore servi
- **Lancement d'un autre programme** : le jeu ne peut que se relancer lui-même. Un autre titre ou un jeu reçu d'une autre console est toujours absent. Le menu HOME n'existe pas : un jeu qui y retourne reprend aussitôt la main.
- **Gyroscope** : il reste au repos. L'écart de référence que la console mesure pour chaque appareil est donc une valeur choisie, sans effet.
- **Caméras** : une image demandée est noire, sans tenir compte du cadrage ni des effets. La taille de chaque transfert vient de celle de la file du matériel, d'après GBATEK.
- **Images de vidéo** (« y2r:u ») : la conversion est finie aussitôt demandée. Le tramage est retenu sans être appliqué, et les facteurs des normes BT.601 et BT.709 sont calculés, non relevés sur une console.
- **Police du système** : ni japonais, ni chinois, ni coréen, ni grec, ni les dessins des boutons de la console ; un point d'interrogation les remplace.
- **Relief** : l'écran du haut montre l'image de l'œil gauche.
- **Codes de retour** : plusieurs sont déduits de la façon dont ils sont construits, sans source qui donne leur valeur exacte (trop de fils, fichier absent, service absent). Un programme qui les compare un à un pourrait s'y tromper.
- **Sauvegardes** : chaque écriture est gardée aussitôt. Sur la console, un jeu qui ne valide pas ses changements les perd. Les anciennes commandes de préparation, que libctru n'utilise plus, manquent : le journal les note.
- **Carte SD** : les majuscules comptent dans les noms, contrairement à une vraie carte. Les archives du système (données partagées, mémoire interne) n'existent pas.
- **Appels système** : ceux des programmes ordinaires. Les ports créés par le programme, le débogage et les processus manquent.
- **Priorités** : deux fils de même priorité ne se partagent pas le processeur ; l'un tourne jusqu'à ce qu'il attende. La part du second processeur accordée à une application n'est pas limitée.
- **Limites par application** : celle des fils (32) est appliquée ; celles des autres objets sont annoncées sans l'être, et la table des poignées a 1 024 places.
- **Console** : la première 3DS seulement, pas la New 3DS. Le bouton HOME, la veille, l'accéléromètre, le gyroscope et le réseau manquent ; le micro n'entend rien et les caméras ne voient rien.
- **Recompilation** : Linux, Android et macOS en ARM 64 bits seulement. Windows, les processeurs Intel et AMD et les téléphones 32 bits interprètent. Un programme qui modifie son propre code est interprété aussi ; celui d'un module est recompilé, car le jeu ne peut pas l'écrire tant qu'il est chargé.
- **`.3dsx`** : le programme démarre comme une application installée. Son archive RomFS est la sienne, sans passer par le lanceur de programmes amateurs. Pour jouer du son, ces programmes exigent sur la carte SD le microprogramme sonore que chacun extrait de sa console (`/3ds/dspfirm.cdc`) ; le cœur n'en a pas besoin et y met un fichier vide de tout code, sauf si la carte a déjà le vrai.

## Vérifications

**Dans le dépôt**, trente-quatre exécutables de test, sur des programmes, des images et des fichiers écrits dans les tests :

| Test | Sujet |
| --- | --- |
| `n3ds_raven_float` | Unité flottante : opérations, arrondis, vecteurs courts, transferts |
| `n3ds_raven_assembler` | Chaque instruction ARM64 produite, face au mot que donne l'assembleur GNU |
| `n3ds_raven_recompiler` | Programmes au hasard, ARM, Thumb et flottants, recompilés et interprétés : mêmes registres, même mémoire, même durée, mêmes fautes ; code qui change. Sans processeur ARM 64 bits, seule la traduction est vérifiée |
| `n3ds_raven_memory` | Pages, droits, accès à cheval, fautes, pages montrées à une autre adresse |
| `n3ds_raven_cartridge` | Fichiers de chaque format, abîmés, tronqués ou chiffrés |
| `n3ds_raven_kernel` | Fils, priorités, synchronisation, attente, mémoire, poignées, limites |
| `n3ds_raven_modules` | Modules de code : adresses corrigées, face aux mots que donne l'assembleur GNU ; liens par nom, par numéro et par place ; module exécuté, retiré, rechargé ; fichiers abîmés, état instantané |
| `n3ds_raven_services` | Chaque service, interrogé comme par un programme |
| `n3ds_raven_jump` | Programme qui se relance : message et sceau remis au suivant, tailles, refus, état instantané |
| `n3ds_raven_circle_pad` | Liaison avec le Circle Pad Pro, commandes, réglage d'usine, file des messages reçus, refus, état instantané |
| `n3ds_raven_street_pass` | Boîtes et messages : fichiers, liste, descriptions, index, limites, sceaux, réponses hors ligne, sauvegarde, état instantané ; messages mal formés et commandes au hasard |
| `n3ds_raven_storage` | Arborescence, place, octets gardés, tronqués ou abîmés |
| `n3ds_raven_files` | Sauvegarde, données supplémentaires et carte SD, demandées comme par un programme |
| `n3ds_raven_sound` | Son compressé, tampons, filtres, voix, volumes, dialogue avec le processeur sonore, débit |
| `n3ds_raven_direct_sound` | Canaux directs : formats, boucles, créneaux, bruit, captures, commandes du programme |
| `n3ds_raven_network` | Connexion, amis, compte, téléchargements, nouvelles et infrarouge d'une console seule |
| `n3ds_raven_offline` | Internet, connexions chiffrées et directes, jeu local, figurines, titres installés, éclairage |
| `n3ds_raven_camera` | Réglages, tailles de transfert, cadence et images reçues |
| `n3ds_raven_microphone` | Fréquences, formats, tampon en boucle, arrêt |
| `n3ds_raven_applets` | Clavier au stylet et à la manette, règles de saisie, vérification par le jeu, erreurs, Mii |
| `n3ds_raven_video` | Images de vidéo : formats, normes, rotations, pavés, sauts entre les lignes |
| `n3ds_raven_font` | Police du système, lue comme par un programme ; chaque caractère dans sa case |
| `n3ds_raven_display` | Formats des tampons, sens de l'image, remplissages |
| `n3ds_raven_transfer` | Copies et conversions d'image, réductions, pavés |
| `n3ds_raven_shader` | Instructions des programmes de sommets, sauts, boucles, constantes |
| `n3ds_raven_shader_batch` | Programmes de sommets par seize : au hasard, comparés au calcul sommet par sommet |
| `n3ds_raven_geometry` | Lecture des sommets, assemblage, découpe, programmes de géométrie |
| `n3ds_raven_drawing` | Tracé partagé : scènes au hasard où images, textures et sommets se recouvrent, peintes par un à quatre fils comme tracé par tracé ; longues listes ; travail compté de même |
| `n3ds_raven_raster` | Couverture, blocs coupés par un bord, image retournée, profondeur, pochoir, mélange, combineurs et étages que rien ne lit, brouillard en table et en droite |
| `n3ds_raven_texture` | Formats, pavés unis, répétitions, filtres, niveaux, cube, projection |
| `n3ds_raven_shadows` | Ombres portées : carte dessinée (obstacles, bords, pénombre), carte relue à plat et en cube (marge, filtre, bord), obstacle et son ombre d'un bout à l'autre |
| `n3ds_raven_lighting` | Lumières, tables, projecteur, distance, relief, reflets, ombre lue dans une texture |
| `n3ds_raven_procedural` | Répétitions, formes, couleurs, niveaux et bruit de la texture procédurale |
| `n3ds_raven_state` | États instantanés : fils en attente, fichiers ouverts, clavier affiché, services en plein travail, heure ; états tronqués, abîmés ou d'un autre programme ; mémoire qui garde son adresse d'une console à l'autre |
| `n3ds_raven_cheats` | Codes de triche sur un programme qui tourne : pages dispersées ou en lecture seule, adresses sans mémoire, instruction remplacée en recompilé et en interprété, boutons, état instantané |

Deux autres passent par l'interface Libretro seule : `libretro_n3ds_screens` (chaque disposition, point par point) et `libretro_smoke_n3ds` (image, son du programme, commandes, stylet, réglages, sauvegarde gardée, rendue ou abîmée, états instantanés, codes de triche, mémoire du jeu, arrêt, redémarrage et relance par le programme), sur un programme écrit pour lui.

Les instructions ARMv6K sont vérifiées avec le CPU ARM commun (`ravenemu_arm_v6`), l'écriture des états avec `ravenemu_state_archive` et chaque type de code de triche avec `ravenemu_action_replay`.

**En local**, hors du dépôt et de la CI :

- **Processeur** comparé à `qemu-arm` sur des programmes tirés au hasard : 180 000 instructions entières et 245 000 flottantes, sans différence.
- **Recompilation**, sous `qemu-aarch64` : 400 000 programmes au hasard, sans différence avec l'interpréteur. Quarante-sept programmes amateurs, texte, 3D, son et services, donnent les mêmes images et le même son, au bit près, sur dix images chacun.
- **Tracé partagé** : les quarante-sept mêmes programmes donnent la même image et le même son, au bit près, avec un, deux et quatre fils, et qu'avant le partage. Mille deux cents listes graphiques au hasard laissent la même mémoire. ThreadSanitizer ne signale rien sur les scènes du test ni sur des listes au hasard.
- **Allègement du tracé** : 800 scènes au hasard, 300 listes graphiques au hasard, les quarante-sept programmes et cinq scènes du jeu donnent les mêmes images qu'avant, au bit près, avec ou sans fils d'aide. 400 de ces scènes sont refaites en ARM64 sous `qemu-aarch64`. Un seul écart, sur une scène lourde parmi 240 : un programme de sommets absurde donnait au pixel une place infinie, et une lumière sans position en sortait noire. Elle éclaire maintenant comme les autres.
- **États instantanés** : les quarante-sept mêmes programmes donnent la même image, le même son et la même mémoire avec ou sans passage par un état toutes les sept images ; changer le nombre de fils du tracé en route n'y change rien, ni, sous `qemu-aarch64`, passer du recompilateur à l'interpréteur. Plus de 9 600 états abîmés exprès, relus sous ASan et UBSan : la moitié sont refusés, les autres se jouent, et aucun ne fait tomber l'hôte.
- **Codes de triche** : les 11 649 codes publics de la base Sharkive passent par le moteur, dont 11 624 acceptés, et le plus long prend moins de 0,2 ms. Ils ne sont pas comparés à une vraie console, et aucun n'a été essayé sur son jeu. 26 000 codes au hasard, dont 6 000 sous ASan et UBSan avec tous les codes publics, ne font rien tomber.
- **Mémoire du jeu** : lue par `rc_libretro`, le code de rcheevos qui relie un cœur Libretro aux succès, avec le numéro de la 3DS. Une condition de succès d'essai s'y déclenche, et l'adresse reste bonne après un redémarrage ou un état relu. Les quarante-sept programmes amateurs donnent la même image et le même son avec ou sans changement de console en route.
- **Un jeu du commerce**, fichier local du propriétaire : titre, scènes en 3D, dialogues, saisie du nom au stylet, déplacements, menu et sauvegarde, retrouvée par une console neuve. Près de 14 000 images sans arrêt. Le son, mesuré sur 25 secondes, n'a ni coupure ni saturation. Le code recompilé pour ARM64, essayé sous qemu au démarrage et dans une scène en 3D, donne la même image et le même son que l'interpréteur, au bit près. L'image est jugée à l'œil : aucune console n'a servi de comparaison.
- **Treize exemples publics de devkitPro**, compilés sur place avec libctru : texte sur les deux écrans, en couleur et en 800 colonnes, boutons, stick, stylet, fils, événements, heure, langue, lecture d'un RomFS, image en 24 bits. Tous s'affichent comme prévu.
- **Services au hasard** : plus de 2,4 millions de messages aux petits services, avec des tampons et des poignées quelconques, sous ASan et UBSan. Aucun ne fait tomber l'hôte.
- **Programmes au hasard** : plus de 4 000 suites d'appels système et de messages aux arguments quelconques, dont 1 200 sous ASan et UBSan. Aucune ne fait tomber l'hôte ni ne le bloque.
- **Caméras, figurines, internet et jeu local** : les exemples publics `camera`, `nfc`, `http` et `uds` vont au bout. Le premier reçoit ses images sans attendre en vain, les autres disent qu'il n'y a personne.
- **Fichiers** : l'exemple public `sdmc` affiche son image lue sur la carte SD. Un programme écrit pour l'occasion, sur la couche fichiers de libctru, crée, ajoute, tronque, liste, renomme et efface, puis retrouve sa sauvegarde à la partie suivante. Plus d'un million de messages au hasard à « fs:USER », sous ASan et UBSan, ne font rien tomber.
- **Son** : l'exemple public `streaming` joue sa note à 392,0 Hz, sans coupure ni écart de niveau ; l'exemple `filters` atténue la sienne de 12,8 dB par le filtre passe-bas, comme le veut le calcul. Près de 500 000 messages au hasard à « dsp::DSP », avec une mémoire partagée quelconque, sous ASan et UBSan, ne font rien tomber.
- **Petits programmes du système** : les exemples publics `software-keyboard` et `mii_selector` ouvrent le clavier et le choix de Mii, reçoivent le texte tapé au stylet, le refusent quand ils le veulent, et acceptent le Mii et sa somme de contrôle.
- **Vingt et un exemples 3D publics de devkitPro**, compilés sur place avec citro3d et citro2d : cubes texturés, relief, théière à contours, cube d'environnement, brouillard, particules, programmes de géométrie, écran de 800 colonnes. Tous donnent une image cohérente, jugée à l'œil : aucune console n'a servi de comparaison. Deux d'entre eux écrivent avec la police du système.
- **Listes graphiques au hasard** : plus de 2 000 listes de commandes, dont plus de 1 000 sous ASan et UBSan, avec des adresses, des tailles et des programmes quelconques. Aucun accès hors limites ; la plus longue prend 1,7 s hors ASan.
