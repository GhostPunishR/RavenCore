# Suites de test publiques du DS, en local

Quatre suites publiques du DS ont été lancées sur RavenNDS. Leurs ROMs ne sont ni dans le dépôt ni dans la CI : elles se compilent et se lancent en local, comme Pokémon Perle. RavenCore ne reprend ni leur code ni leurs données : GBATEK reste la référence, et leurs résultats ne servent de mesure que là où GBATEK ne dit rien.

| Suite | Ce qu'elle vérifie | Résultat sur RavenNDS |
| --- | --- | --- |
| armwrestler | Instructions ARM et Thumb de l'ARM9 | Toutes les pages passent |
| arm7wrestler | Les mêmes sur l'ARM7 | Toutes les pages passent, sauf « ARM V5TE » |
| rockwrestler (version du 2 avril 2023) | IPC (IPCSYNC, IPCFIFO et ses IRQ), division et racine carrée, WRAMCNT, VRAMCNT, TCM, codes de condition, instructions ARMv5 et passage ARM/Thumb | Les 23 tests passent ; les deux pages « Initial State » affichent des valeurs, sans verdict |
| polyrastertest | Remplissage des polygones 3D, comparé à des captures d'une console | 2 tests sur 100 ; voir plus bas |

## arm7wrestler : la page « ARM V5TE »

L'ARM7 est un ARMv4T. Cette page lui fait exécuter des instructions de l'ARMv5TE (`CLZ`, `LDRD`, `MRC`, `QADD`) et vérifie lesquelles déclenchent l'exception d'instruction indéfinie. Pour le savoir, elle installe son propre gestionnaire à 380FFDCh. GBATEK (« DS Interrupts ») décrit cette adresse : le BIOS d'origine y appelle le gestionnaire de débogage de l'ARM7. Le gestionnaire de la page lit et corrige ensuite l'adresse de retour à une position fixe de la pile que bâtit ce BIOS. GBATEK ne décrit pas cette pile.

Le BIOS HLE de RavenCore boucle sur le vecteur d'instruction indéfinie : la page s'arrête à sa première instruction. Aucun jeu connu n'exécute d'instruction ARMv5 sur l'ARM7 ; l'écart reste ouvert.

## polyrastertest

Le test dessine 100 scènes et compare chaque image à une capture faite sur une console. En local, un banc d'essai rejoue ces scènes dans le moteur 3D de RavenNDS par les ports de géométrie (GBATEK), capture la 3D seule, puis compare ligne par ligne.

- **Mesures utilisables : tests 1 à 37.** Au-delà, le fichier des captures ne suit plus la liste des scènes : dès le test 38, le premier à relever les couleurs, ses données ne correspondent plus aux polygones dessinés. Ces 63 tests ne servent donc pas encore de référence.
- **Corrigé : l'arrondi du Y des sommets.** GBATEK (« VIEWPORT ») donne `(y + w) × hauteur / 2w + Y1`, Y montant depuis le bas, sans dire comment arrondir. La console tronque dans le sens du balayage, de haut en bas ; RavenCore tronquait vers le bas de l'écran. Sur les tests 1 à 37, les points faux passent de 6 250 à 2 586, et les tests 2 et 5 réussissent.
- **Restant, absent de GBATEK** :
  - les bords gauche et droit, inclus ou non selon leur pente : l'essentiel des 2 586 points faux ;
  - le marquage des contours, l'anticrénelage, le découpage et les limites par ligne, que les tests 38 à 100 mesurent mais que ce banc ne peut pas encore lire.
