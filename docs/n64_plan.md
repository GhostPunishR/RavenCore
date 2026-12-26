# Cœur Nintendo 64 : plan

Ce document décrit le cœur Nintendo 64 de RavenCore (`cores/n64/`) : ses règles de travail, son organisation, ce qui fonctionne, ce qui manque et comment il est vérifié. Le cœur est en construction : il n'a encore ni cœur Libretro ni API, et **aucun jeu n'y tourne**.

## Règles de travail

Le code est écrit pour RavenCore, comme les autres cœurs ([CONTRIBUTING.md](../CONTRIBUTING.md), règle 4) :

- **Aucun code, aucune table et aucune donnée d'un autre émulateur** ni d'une suite de tests.
- **Aucune ROM de la PIF, aucun BIOS** : le démarrage direct reproduit leur effet, puis exécute le programme de démarrage (IPL3) contenu dans la cartouche du joueur.
- **Pas de documentation confidentielle** : les manuels du kit de développement de Nintendo ne servent pas de source.

| Source | Ce qu'elle donne |
| --- | --- |
| [n64docs](https://n64.readthedocs.io/) | Carte mémoire, registres du RCP, PIF, démarrage |
| Architecture MIPS III, telle que publiée | Instructions, exceptions, TLB |
| Résultats de tests mesurés sur console (n64-systemtest, nemu64-test) | Cas limites : masques des registres, arrondis, copies mal alignées. La règle en est déduite et réécrite ; ni leur code ni leurs données n'entrent dans le dépôt |

## Organisation

L'espace de noms est `ravenemu::n64`, la cible CMake `n64_raven_core`. Les dossiers portent les mêmes noms que dans les autres cœurs.

| Dossier | Contenu |
| --- | --- |
| `cpu/` | VR4300 : entiers (`integer_unit`), accès mémoire (`memory_unit`), registres système (`system_control`), TLB (`tlb`), flottants (`float_unit`, `float_arithmetic`), décodage et boucle (`interpreter`), exceptions (`cpu`) |
| `memory/` | RDRAM et ses registres, bus physique |
| `machine/` | Assemblage, ordonnanceur, démarrage direct |
| `interrupts/` | Interface MIPS du RCP (MI) et lignes d'interruption du processeur |
| `cartridge/` | Image de la cartouche dans ses trois ordres d'octets, en-tête, circuit de démarrage (CIC) |
| `dma/` | Interface périphérique (PI) : bus et copies de la cartouche |
| `serial/` | Interface série (SI), RAM de la PIF, dialogue avec les manettes |
| `input/` | État d'une manette |
| `ppu/` | Interface vidéo (VI) ; registres du RDP |
| `apu/` | Interface audio (AI) |
| `rsp/` | RSP : mémoires, registres et DMA (`signal_processor`), unité scalaire (`scalar_unit`), unité vectorielle (`vector_unit` et ses opérations par famille : `vector_multiply`, `vector_arithmetic`, `vector_select`, `vector_divide`, `vector_memory`), huit voies calculées ensemble sur l'hôte (`lane_vector`) |

Quelques choix :

- **Temps en cycles du VR4300** (93,75 MHz). L'ordonnanceur tient une date par événement ; le processeur s'exécute jusqu'à la plus proche.
- **Mémoires dans l'ordre d'octets de la console** (gros-boutiste). Une copie DMA est une copie d'octets ; le processeur convertit à la lecture.
- **Flottants exacts sans toucher au mode d'arrondi de l'hôte** : l'opération se fait au plus près, son erreur exacte est retrouvée, et l'arrondi demandé s'en déduit. Le résultat est le même sur tous les compilateurs. La compilation interdit donc les multiplications-additions fusionnées (`-ffp-contract=off`).
- **RSP par tranches de 128 instructions**, une par cycle du RCP, placées par l'ordonnanceur entre celles du processeur. Le déroulement est le même à chaque exécution.
- **Accumulateur du RSP en trois tiers de 16 bits**, comme le lit `VSAR`. Une opération sur huit voies devient quelques instructions vectorielles de l'hôte (SSE2 ou NEON), écrites avec les vecteurs de GCC et de Clang ; les autres compilateurs prennent une boucle qui donne les mêmes résultats.
- **Table des inverses du RSP calculée à la compilation**, d'après sa définition (1/x et 1/√x) : aucune table n'est recopiée.

## Étapes

| Étape | Contenu | État |
| --- | --- | --- |
| 1. Fondations | VR4300, TLB, flottants, mémoire, interfaces du RCP, démarrage direct, image non accélérée, manettes | Fait |
| 2. RSP | Unité scalaire, unité vectorielle, synchronisation avec le processeur | Fait |
| 3. RDP | Rendu logiciel : rectangles, triangles, textures, combineur, mélange, profondeur | À faire |
| 4. Jeux | Sauvegardes (EEPROM, SRAM, FlashRAM, Controller Pak), états instantanés, cœur Libretro d'essai | À faire |
| 5. Vitesse | Mesures sur téléphone, puis recompilation dynamique et rendu sur plusieurs fils si nécessaire | À faire |

**La vitesse est le principal risque.** Une Nintendo 64 demande bien plus de calcul qu'un DS : un processeur à 93,75 MHz, un processeur vectoriel et un rendu 3D texturé. Un interpréteur et un rendu logiciel peuvent ne pas suffire sur un téléphone. Une trame dure 16,7 ms. Sur la machine de développement (x86-64), le processeur seul en prend de 5 à 10. Le RSP en ajoute environ 6 s'il ne s'arrête jamais, sur un mélange d'instructions de toutes les familles :

| Instructions du RSP | Clang, ns par instruction | GCC |
| --- | ---: | ---: |
| Scalaires | 3,1 | 4,4 |
| Produits | 8,6 | 12,9 |
| Sommes et logique | 6,0 | 7,2 |
| Comparaisons et bornes | 6,7 | 8,2 |
| Accès vectoriels | 6,1 | 8,4 |
| Mélange | 5,9 | 8,1 |

Rien n'a été mesuré sur un téléphone, et le RDP n'est pas compté.

## Limites connues

- **Temps** : chaque instruction coûte 2 cycles. Les caches, les attentes de la mémoire et la durée propre à chaque instruction ne sont pas émulés ; les ROMs qui comptent les instructions par trame échouent.
- **Caches** : les instructions `CACHE` sont acceptées sans effet. Un programme qui relit exprès une donnée périmée verrait la nouvelle.
- **Image** : la mémoire d'image est montrée point pour point, à sa résolution, sans l'agrandissement ni les filtres de la VI.
- **Processeur** : l'ordre des octets inversé (Status.RE) et quelques détails du mode utilisateur manquent.
- **RCP** : le mode de répétition de la MI, les copies de la RDRAM vers la cartouche et l'extension 64DD manquent.
- **Temps du RSP** : une instruction par cycle. La console en exécute parfois deux à la fois (une scalaire et une vectorielle) et attend quand un résultat n'est pas prêt ; rien de cela n'est émulé. Ses copies DMA sont immédiates, et le processeur peut voir ses écritures avec une tranche de retard.
- **Codes vectoriels inutilisés du RSP** (`0x1C`, `0x1E`, `0x1F`, `0x3C` à `0x3F`) : deux jeux de mesures publics se contredisent sur ce qu'ils laissent dans l'accumulateur. RavenCore suit nemu64-test, qui isole l'instruction de la multiplication précédente : la somme des deux opérandes, et rien pour `0x3F`.

## Vérifications

**Dans le dépôt** : huit exécutables de test, sur des programmes MIPS et des cartouches écrits dans les tests, sans aucune ROM : `n64_raven_cpu`, `n64_raven_tlb`, `n64_raven_float`, `n64_raven_memory`, `n64_raven_machine`, et pour le RSP `n64_raven_signal`, `n64_raven_vector` et `n64_raven_vector_memory`.

**En local**, hors du dépôt et de la CI :

- **Flottants** : 512 000 additions, produits, quotients et racines, dans les quatre arrondis, comparés à un calcul exact en fractions. Aucun écart, avec GCC comme avec Clang.
- **Entrées au hasard** : code, registres et images de cartouche aléatoires sous ASan et UBSan. Aucune erreur.
- **RSP, deux écritures comparées** : une première version, voie par voie, et la version actuelle exécutent les mêmes 24 200 programmes tirés au hasard. Registres, drapeaux, accumulateur et DMEM sont identiques, avec Clang, GCC, en 32 bits et sans les vecteurs de l'hôte.
- **RSP, tests éprouvés** : 74 erreurs introduites une à une dans une copie du code. Les tests du dépôt les attrapent toutes.
- **ROMs de Peter Lemon** (domaine public) : 122 ROMs des dossiers `HelloWorld`, `CPUTest` et `FrameBuffer`, 30 trames chacune, comparées aux images publiées avec elles, au cadrage vertical près. **92 donnent la même image.** Les 30 autres :

| ROMs | Raison |
| ---: | --- |
| 14 | Exceptions : la ROM attend `0x241000E0` dans Status, sans doute la valeur que laisse la cartouche de développement de son auteur ; après la PIF, Status vaut `0x34000000`. Toutes les autres vérifications passent |
| 4 | Attendent `Count` plus de 30 trames. Menées à 400 trames, l'une est identique, une autre diffère par Status comme ci-dessus ; les deux dernières affichent « PASS » partout, avec des compteurs ou un Cause de départ différents |
| 1 | Copie mal alignée : seule la valeur de départ d'un registre de la PI diffère |
| 2 | `SB` et `SH` : « PASS » partout ; le haut de l'image publiée est décalé d'une ligne |
| 2 | Image de 16 bits : l'image publiée est réduite à quelques niveaux de couleur ; les points affichés sont ceux de la ROM |
| 2 | Demandent le RDP (étape 3) |
| 5 | Pas d'image publiée, ou illisible : les deux divisions affichent « PASS » partout, les deux mesures de temps échouent (voir les limites), et la liste des registres système ne diffère que par Status |

- **ROMs de Peter Lemon pour le RSP** : 56 ROMs du dossier `RSPTest`, 60 trames chacune. **38 donnent la même image.** Les 18 autres :

| ROMs | Raison |
| ---: | --- |
| 11 | « PASS » partout ; l'image publiée répète une rangée de points ou décale l'en-tête |
| 6 | Codes vectoriels inutilisés : seul l'accumulateur diffère (voir les limites) |
| 1 | Demande le RDP (étape 3) |

- **Démonstrations du dossier `RSP`** : 13 ROMs, 40 trames chacune. 4 donnent la même image et 8 demandent le RDP. La dernière (`FastQuantizationMultiBlock16BIT`) décode une image JPEG : son résultat diffère de l'image publiée, mais suit à la précision de l'écran près un décodage exact des données contenues dans la ROM.
