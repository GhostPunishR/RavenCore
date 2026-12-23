# Suites de test publiques du DS, en local

Six suites publiques du DS ont été lancées sur RavenNDS. Leurs ROMs ne sont ni dans le dépôt ni dans la CI : elles se compilent et se lancent en local, comme Pokémon Perle. RavenCore ne reprend ni leur code ni leurs données : GBATEK reste la référence, et leurs résultats ne servent de mesure que là où GBATEK ne dit rien.

| Suite | Ce qu'elle vérifie | Résultat sur RavenNDS |
| --- | --- | --- |
| armwrestler | Instructions ARM et Thumb de l'ARM9 | Toutes les pages passent |
| arm7wrestler | Les mêmes sur l'ARM7 | Toutes les pages passent, sauf « ARM V5TE » |
| rockwrestler (version du 2 avril 2023) | IPC (IPCSYNC, IPCFIFO et ses IRQ), division et racine carrée, WRAMCNT, VRAMCNT, TCM, codes de condition, instructions ARMv5 et passage ARM/Thumb | Les 23 tests passent ; les deux pages « Initial State » affichent des valeurs, sans verdict |
| gbe-plus-nds-tests (version du 22 août 2020) | Sur l'ARM9 : DMA, bits de IF, division et racine carrée, accès non alignés et miroirs de la mémoire, décalages Thumb, timers | Les 48 tests à verdict passent ; deux pages affichent des valeurs, voir plus bas |
| polyrastertest | Remplissage des polygones 3D, comparé à des captures d'une console | 5 tests sur 100 ; voir plus bas |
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

Le test dessine 100 scènes et compare chaque image à une capture faite sur une console. En local, un banc d'essai rejoue ces scènes dans le moteur 3D de RavenNDS par les ports de géométrie (GBATEK), capture la 3D seule, puis compare ligne par ligne.

- **Mesures utilisables : tests 1 à 37.** Au-delà, le fichier des captures ne suit plus la liste des scènes : dès le test 38, le premier à relever les couleurs, ses données ne correspondent plus aux polygones dessinés. Ces 63 tests ne servent donc pas encore de référence.
- **Corrigé : l'arrondi du Y des sommets.** GBATEK (« VIEWPORT ») donne `(y + w) × hauteur / 2w + Y1`, Y montant depuis le bas, sans dire comment arrondir. La console tronque dans le sens du balayage, de haut en bas ; RavenCore tronquait vers le bas de l'écran. Sur les tests 1 à 37, les points faux passent de 6 250 à 2 586, et les tests 2 et 5 réussissent.
- **Corrigé : les lignes** (nds-interp, plus bas). Les tests 21 (fil de fer), 24 (segment) et 26 (triangle vu par la tranche) réussissent, et les quadrilatères repliés des tests 27 à 29 sont remplis au lieu d'être pris pour des lignes : les points faux passent de 2 586 à 1 243.
- **Restant, absent de GBATEK** :
  - les bords gauche et droit, inclus ou non selon leur pente : l'essentiel des 1 243 points faux ; la règle des pentes de nds-interp devrait s'y appliquer aussi ;
  - le marquage des contours, l'anticrénelage, le découpage et les limites par ligne, que les tests 38 à 100 mesurent mais que ce banc ne peut pas encore lire.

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
