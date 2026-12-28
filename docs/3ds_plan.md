# Cœur Nintendo 3DS : plan

Ce document décrit le cœur Nintendo 3DS de RavenCore (`cores/n3ds/`) : ses règles de travail, son organisation, ce qui fonctionne, ce qui manque et comment il est vérifié. **Le cœur en est à sa première étape : de petits programmes amateurs en mode texte y tournent, aucun jeu.** Il n'a ni 3D, ni son, ni sauvegardes, ni cœur Libretro, ni API C.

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
| [libctru](https://github.com/devkitPro/libctru), la bibliothèque des programmes amateurs | Ce que les programmes attendent du noyau et des services : numéros, messages, mémoires partagées. Rien n'en est recopié |

## Fichiers acceptés

| Fichier | État |
| --- | --- |
| `.3dsx` (programmes amateurs), avec leur RomFS | Lu |
| `.3ds`, `.cci`, `.cxi` **déjà déchiffrés** | Lu : programme, code compressé, RomFS. Aucun vrai jeu n'a été essayé |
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
| `kernel/` | Noyau : ordonnanceur, attente et priorités (`kernel`), fils (`thread`), événements, mutex, sémaphores et minuteries (`synchronization`), poignées (`handle_table`), mémoire du programme (`process_memory`), appels système (`system_calls`), pages d'information lues par les programmes (`system_pages`), horloge (`clock`), codes de retour (`result`) |
| `services/` | Messages (`request`), gestionnaire « srv: » (`service_manager`) et services : « APT » (`applet_service`), « gsp::Gpu » (`graphics_service`), « hid:USER » (`input_service`), « fs:USER » (`file_service`, `file_session`), « cfg:u » (`config_service`), « ptm:u » (`power_service`), « ndm:u » (`network_daemon_service`), « err:f » (`error_service`) |
| `memory/` | Mémoires physiques (`physical_memory`), pages et droits vus par le programme (`address_space`), pages libres (`page_allocator`) |
| `cartridge/` | Lecture des fichiers : `threedsx`, `ncsd`, `ncch`, `exefs`, `romfs`, code compressé (`code_compression`), accès borné au fichier (`file_view`), programme prêt à charger (`program`) |
| `ppu/` | Écrans (`display`), registres de l'image (`registers`), remplissage de mémoire (`memory_fill`) |
| `input/` | Boutons, stick et stylet |
| `machine/` | Assemblage de la console, une image à la fois |

Quelques choix :

- **Temps en cycles du processeur** (268 111 856 Hz). Une instruction dure un cycle et un appel système 200 : ce sont des ordres de grandeur, pas des mesures. Une image dure 24 × 451 × 414 cycles, soit 59,83 images par seconde.
- **Deux processeurs en tranches alternées de 20 000 cycles** (75 µs), sur un seul fil de l'hôte : le premier est à l'application, le second au système et aux programmes qui le demandent. Le déroulement est le même à chaque exécution.
- **Personne n'est prêt : l'horloge avance d'un coup** jusqu'à la prochaine échéance. Un programme qui attend la prochaine image ne coûte presque rien.
- **Réservations de `LDREX` perdues à chaque tranche** et à chaque changement de fil : l'autre processeur a pu écrire entre-temps.
- **Priorité héritée** : un fil qui tient un mutex prend l'urgence du plus pressé de ceux qui l'attendent.
- **Rien n'est cru sur parole.** Une adresse, une taille ou une poignée vient du programme, donc peut-être d'un fichier abîmé : chaque accès vérifie la page et ses droits. Une faute arrête le programme avec son motif, son fil et son instruction ; elle n'atteint pas l'hôte.
- **Ce que le cœur ne sait pas faire se voit** : service absent, commande inconnue ou réglage inconnu sont notés au journal, et le programme reçoit une erreur.
- **Flottants exacts sans toucher au mode d'arrondi de l'hôte**, par le même calcul que le cœur Nintendo 64 (`ravenemu/float_arithmetic.hpp`).

## Étapes

| Étape | Contenu | État |
| --- | --- | --- |
| 1. Fondations | Processeur, flottants, mémoire, lecture des fichiers, noyau, premiers services, écrans par tampon d'image, commandes | Fait ; codes de retour à vérifier |
| 2. Services | Sauvegardes, carte SD, archives et réglages manquants, clavier et autres petits programmes du système | À faire |
| 3. Image | Processeur graphique PICA200 : listes de commandes, programmes de sommets, triangles, textures, combineurs, transferts d'image | À faire |
| 4. Son | Service du son et mélange des voix | À faire |
| 5. Libretro | Cœur d'essai, états instantanés, sauvegardes | À faire |
| 6. Vitesse | Recompilation dynamique pour ARM64, rendu par le processeur graphique du téléphone | À faire |

**La vitesse est le principal risque, et de loin.** Une 3DS a deux processeurs à 268 MHz et un processeur graphique programmable. L'interpréteur sert à écrire et à vérifier le cœur ; il ne suffira pas aux jeux sur un téléphone. L'étape 6 n'est donc pas un réglage final mais une partie du travail, comme les deux précédentes.

Mesures sur la machine de développement (x86-64, GCC), une image devant tenir en 16,7 ms :

| Programme | Durée d'une image |
| --- | ---: |
| Texte à l'écran, qui attend l'image suivante | 0,02 ms |
| Calcul sans pause sur un seul des deux processeurs (entiers, copies, flottants) | 34 ms |

Soit environ 7,6 ns par instruction. Un vrai jeu attend une partie du temps, mais il ajoute le second processeur, l'image et le son, et un téléphone est plus lent que cette machine.

## Limites connues

- **Aucun jeu du commerce n'a été essayé**, faute d'image 3D, de sauvegardes et de son : la plupart s'arrêteraient au démarrage.
- **3D** : les listes de commandes et les transferts d'image sont notés au journal et signalés comme finis, sans rien dessiner. Seuls s'affichent les programmes qui écrivent eux-mêmes leur image.
- **Relief** : l'écran du haut montre l'image de l'œil gauche.
- **Codes de retour** : plusieurs sont déduits de la façon dont ils sont construits, sans source qui donne leur valeur exacte (trop de fils, fichier absent, service absent). Un programme qui les compare un à un pourrait s'y tromper.
- **Appels système** : ceux des programmes ordinaires. Les ports créés par le programme, le débogage et les processus manquent.
- **Priorités** : deux fils de même priorité ne se partagent pas le processeur ; l'un tourne jusqu'à ce qu'il attende. La part du second processeur accordée à une application n'est pas limitée.
- **Limites par application** : celle des fils (32) est appliquée ; celles des autres objets sont annoncées sans l'être, et la table des poignées a 1 024 places.
- **Console** : la première 3DS seulement, pas la New 3DS. Le bouton HOME, la veille, l'accéléromètre, le gyroscope, les caméras, le micro et le réseau manquent.
- **`.3dsx`** : le programme démarre comme une application installée. Son archive RomFS est la sienne, sans passer par le lanceur de programmes amateurs.

## Vérifications

**Dans le dépôt**, six exécutables de test, sur des programmes et des fichiers écrits dans les tests :

| Test | Sujet |
| --- | --- |
| `n3ds_raven_float` | Unité flottante : opérations, arrondis, vecteurs courts, transferts |
| `n3ds_raven_memory` | Pages, droits, accès à cheval, fautes |
| `n3ds_raven_cartridge` | Fichiers de chaque format, abîmés, tronqués ou chiffrés |
| `n3ds_raven_kernel` | Fils, priorités, synchronisation, attente, mémoire, poignées, limites |
| `n3ds_raven_services` | Chaque service, interrogé comme par un programme |
| `n3ds_raven_display` | Formats des tampons, sens de l'image, remplissages |

Les instructions ARMv6K sont vérifiées avec le CPU ARM commun (`ravenemu_arm_v6`).

**En local**, hors du dépôt et de la CI :

- **Processeur** comparé à `qemu-arm` sur des programmes tirés au hasard : 180 000 instructions entières et 245 000 flottantes, sans différence.
- **Treize exemples publics de devkitPro**, compilés sur place avec libctru : texte sur les deux écrans, en couleur et en 800 colonnes, boutons, stick, stylet, fils, événements, heure, langue, lecture d'un RomFS, image en 24 bits. Tous s'affichent comme prévu.
- **Programmes au hasard** : plus de 4 000 suites d'appels système et de messages aux arguments quelconques, dont 1 200 sous ASan et UBSan. Aucune ne fait tomber l'hôte ni ne le bloque.
