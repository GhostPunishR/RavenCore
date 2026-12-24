# Suites de test publiques du DS, en local

Six suites publiques du DS ont été lancées sur RavenNDS. Leurs ROMs ne sont ni dans le dépôt ni dans la CI : elles se compilent et se lancent en local, comme Pokémon Perle. RavenCore ne reprend ni leur code ni leurs données : GBATEK reste la référence, et leurs résultats ne servent de mesure que là où GBATEK ne dit rien.

| Suite | Ce qu'elle vérifie | Résultat sur RavenNDS |
| --- | --- | --- |
| armwrestler | Instructions ARM et Thumb de l'ARM9 | Toutes les pages passent |
| arm7wrestler | Les mêmes sur l'ARM7 | Toutes les pages passent, sauf « ARM V5TE » |
| rockwrestler (version du 2 avril 2023) | IPC (IPCSYNC, IPCFIFO et ses IRQ), division et racine carrée, WRAMCNT, VRAMCNT, TCM, codes de condition, instructions ARMv5 et passage ARM/Thumb | Les 23 tests passent ; les deux pages « Initial State » affichent des valeurs, sans verdict |
| gbe-plus-nds-tests (version du 22 août 2020) | Sur l'ARM9 : DMA, bits de IF, division et racine carrée, accès non alignés et miroirs de la mémoire, décalages Thumb, timers | Les 48 tests à verdict passent ; deux pages affichent des valeurs, voir plus bas |
| polyrastertest | Remplissage des polygones 3D, comparé à des captures d'une console | 69 captures identiques sur 70, sans capture pour 31 tests ; voir plus bas |
| nds-interp (version du 3 juin 2021) | Tracé des lignes 3D, comparé à des relevés d'une console | Les 198 404 segments sont identiques ; voir plus bas |

## arm7wrestler : la page « ARM V5TE »

L'ARM7 est un ARMv4T. Cette page lui fait exécuter des instructions de l'ARMv5TE (`CLZ`, `LDRD`, `MRC`, `QADD`) et vérifie lesquelles déclenchent l'exception d'instruction indéfinie. Pour le savoir, elle installe son propre gestionnaire à 380FFDCh. GBATEK (« DS Interrupts ») décrit cette adresse : le BIOS d'origine y appelle le gestionnaire de débogage de l'ARM7. Le gestionnaire de la page lit et corrige ensuite l'adresse de retour à une position fixe de la pile que bâtit ce BIOS. GBATEK ne décrit pas cette pile.

Le BIOS HLE de RavenCore boucle sur le vecteur d'instruction indéfinie : la page s'arrête à sa première instruction. Aucun jeu connu n'exécute d'instruction ARMv5 sur l'ARM7 ; l'écart reste ouvert.

## gbe-plus-nds-tests

Six programmes en assembleur, pour l'ARM9 seul, assemblés en local avec les binutils GNU. Le programme des timers ne s'assemble pas tel quel : son `common.s` définit deux fois les mêmes étiquettes. La copie locale renomme le second jeu.

| Programme | Tests à verdict | Résultat |
| --- | --- | --- |
| DMA | Transferts des quatre canaux, remplissages | 8 sur 8 |
| IRQ | Bits de IF : VBlank, HBlank, VCount, timers 0 à 3, DMA 0 à 3 | 11 sur 11 |
| Math | Division (trois modes, division par zéro, valeurs maximales), racine carrée sur 32 et 64 bits | 9 sur 9 |
| Memory | Lectures et écritures non alignées sur 16 et 32 bits, BIOS de l'ARM9, slot GBA désélectionné, miroirs (RAM principale, WRAM partagée, palettes, OAM, ITCM) | 11 sur 11 |
| THUMB | `LSL` et `LSR` immédiats (0, 16 et 31) | 6 sur 6 |
| Timer | Cascade, arrêt, valeur de rechargement | 3 sur 3 |

Deux pages affichent des valeurs sans les juger :

- **Timer, diviseurs** : le compte du timer 0 pendant 5 trames, à chaque diviseur. GBATEK donne 560 190 cycles par trame à 33,51 MHz : 5 trames font AAF4h à F/64, 2ABDh à F/256 et AAFh à F/1024, les valeurs affichées. À F/1, BD27h est à 15 cycles des 5 trames exactes (BD36h) : le temps des boucles qui guettent VCOUNT.
- **Memory, « BIOS RAM USAGE »** : ce que le firmware laisse en RAM principale. Sur RavenNDS, c'est le démarrage direct qui l'écrit, d'après GBATEK : identifiant de la puce, démarrage normal (1), pseudo et étalonnage de l'écran tactile des réglages. Le compteur de trames reste à 0 : GBATEK n'en donne qu'un exemple, relevé sous un autre émulateur.

## polyrastertest

Le test dessine 100 scènes et compare chaque image à une capture faite sur une console (une New 3DS XL en mode DS, d'après l'auteur, qui ne connaît pas de différence avec une DS). En local, un banc d'essai rejoue ces scènes dans le moteur 3D de RavenNDS par les ports de géométrie (GBATEK), capture la 3D seule, puis compare point par point. RavenCore n'en reprend ni le code ni les données : la règle de `ppu/raster/rasterizer.hpp` vient des captures seules.

| | Avant | Après |
| --- | --- | --- |
| Captures identiques, sur 70 | 18 | 69 |
| Points faux | 2 683 | 8 |
| Couleurs fausses | 62 | 0 |

- **Mesures utilisables : 70 captures.** Le fichier fourni ne suit pas la liste des scènes : il s'arrête à la 70e capture. Il couvre les tests 1 à 37, 60 à 82 et 92 à 100, plus une scène retirée de la liste. Les tests 38 à 59 (marquage des contours) et 83 à 91 (limites par ligne) n'ont pas de capture : ils ne vérifient rien ici.
- **Arrondi du Y des sommets.** GBATEK (« VIEWPORT ») donne `(y + w) × hauteur / 2w + Y1`, Y montant depuis le bas, sans dire comment arrondir. La console tronque dans le sens du balayage, de haut en bas.
- **Sens des sommets** : celui des trois premiers, avant l'arrondi à l'écran. Il décide du bord gauche et du bord droit, même si le polygone se croise ensuite.
- **Bords** : ils suivent la règle des pentes de nds-interp, plus bas. En petite taille, un bord plus large que haut est compris s'il est au-dessus du polygone, exclu s'il est dessous, sauf sur la dernière ligne d'un bas plat ; un autre bord est compris à gauche, exclu à droite. Un bord droit vertical est toujours décalé d'un point vers la gauche, sauf si le bord gauche est vertical au même endroit.
- **Bords croisés** : chacun prend la place de l'autre, par son point intérieur.
- **Anticrénelage** : les captures ne relèvent que les points visibles. Les points de couverture nulle, donc invisibles, confirment la formule de `ppu/raster/anti_aliasing.hpp`, à 8 points près. La valeur des autres couvertures reste un choix de RavenCore.
- **Restant : 8 points du test 71**, un quadrilatère croisé, forme que GBATEK interdit, dessiné avec l'anticrénelage.

## nds-interp

Un programme trace, sur une console, tous les segments qui partent d'un des quatre coins de l'écran, sans anticrénelage, et relève le premier et le dernier point de chaque ligne de l'écran. En local, un banc d'essai trace les mêmes segments avec le rastériseur de RavenNDS et compare les deux, ligne par ligne. RavenCore ne reprend pas l'algorithme fourni avec ces relevés, qui n'a pas été lu : la règle de `ppu/raster/edge_slope.hpp` vient des relevés seuls.

| | Avant | Après |
| --- | --- | --- |
| Segments identiques à la console, sur 198 404 | 1 092 | 198 404 |
| Points dessinés par RavenNDS, pour un point sur la console | 1,97 | 1 |

La règle, absente de GBATEK :

- **Extrémités** : le sommet du bas est exclu, et celui de droite pour un segment horizontal.
- **Pente** : largeur × (1 / hauteur), l'inverse tronqué à 18 bits de fraction. Aucune autre précision, de 12 à 24 bits, ni une division exacte ne retrouvent les relevés.
- **Segment plus haut que large** : un point par ligne de l'écran.
- **Autres segments** : la position a un demi-point d'avance, et chaque ligne s'arrête au point qui précède le début de la suivante, sans recouvrement. Cette fin ignore les 9 bits bas de la position, ce qui laisse parfois un trou d'un point : 1 442 lignes de l'écran par coin.
- **Vers la gauche** : le miroir du même segment vers la droite.
