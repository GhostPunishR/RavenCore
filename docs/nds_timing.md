# Temps entre l'ARM9 et l'ARM7 du cœur NDS

Ce document établit les références de précision demandées par l'audit (point A6). Il mesure ce qu'un CPU du DS voit des actions de l'autre, et quand. La mesure se fait dans le cœur ; elle est à refaire sur une vraie console. **Le modèle du cœur ne change pas ici :** toute modification de l'ordre ou de la taille des tranches attend la comparaison avec le matériel.

## Le modèle actuel

`Machine::run_until` découpe le temps en tranches. Une tranche s'arrête au prochain événement de l'ordonnanceur (écran, minuteur, cartouche, SPI, horloge, géométrie), et au plus tard après `Machine::max_slice` cycles système (64, soit 1,9 µs).

Dans chaque tranche :
1. l'ARM9 s'exécute jusqu'à la fin de la tranche ;
2. l'ARM7 s'exécute à son tour sur la même tranche ;
3. les événements échus sont traités.

Deux conséquences :
- **L'ARM7 voit trop tôt ce que l'ARM9 écrit.** Une écriture de l'ARM9 en fin de tranche est déjà visible au début de la tranche de l'ARM7.
- **L'ARM9 voit trop tard ce que l'ARM7 écrit.** Il ne voit une écriture de l'ARM7 qu'à la tranche suivante.

Sur un aller-retour, le retard total est d'au plus une tranche. Un événement, lui, coupe la tranche à sa date : le drapeau d'IRQ d'un minuteur se lève à l'heure exacte.

## La sonde de temps

`cores/nds/homebrew/timing_arm9.c` et `timing_arm7.c` forment un homebrew écrit pour RavenCore, sans libnds. Ils sont compilés par la CI en `raven_timing.nds` (artefact `raven-timing-nds`). Chaque mesure est faite 16 fois. Chaque essai commence quelques cycles plus tard que le précédent, pour couvrir les phases d'une tranche.

Toutes les durées sont lues sur **une seule horloge**, le minuteur 0 de l'ARM9 en F/1, en cycles de 33 MHz. Un aller-retour ARM9 → ARM7 → ARM9 ne dépend donc pas du décalage entre les minuteurs des deux CPU.

| Mesure | Ce qui est mesuré |
| --- | --- |
| IPCSYNC | L'ARM9 écrit une valeur dans IPCSYNC, l'ARM7 la renvoie, l'ARM9 l'attend. |
| RAM | Même aller-retour par deux mots de RAM principale, sur des lignes de cache distinctes. |
| FIFO IPC | Même aller-retour par la FIFO de l'IPC. |
| IF minuteur | Le minuteur 1 (F/1, IRQ demandée, IME éteint) déborde. À la vue du drapeau dans IF, son compteur donne les cycles écoulés depuis le débordement. |
| DMA 256 mots | Copie DMA immédiate de 256 mots de 32 bits, de la RAM principale vers la RAM principale. |

Le test `nds_raven_timing` lance la ROM dans le cœur et relit les durées en RAM principale (`timing.h`). Il les affiche et vérifie les bornes du modèle :
- un aller-retour reste sous une tranche plus 32 cycles de boucles d'attente ;
- le drapeau du minuteur se voit toujours au même nombre de cycles ;
- la DMA dure toujours le même temps, à un cycle près (l'ARM9 compte en demi-cycles) ;
- deux lancements donnent les mêmes durées.

## Mesures dans le cœur

En cycles de 33 MHz, minimum et maximum sur 16 essais, avec la tranche actuelle de 64 cycles :

| Mesure | min | max |
| --- | --- | --- |
| IPCSYNC | 17 | 76 |
| RAM | 19 | 75 |
| FIFO IPC | 20 | 77 |
| IF minuteur | 12 | 12 |
| DMA 256 mots | 2 703 | 2 704 |

Les allers-retours s'étalent sur environ une tranche, selon la phase de l'écriture dans la tranche. Le minimum correspond aux deux boucles d'attente seules. Le drapeau du minuteur, lui, ne dépend pas de la tranche : 12 cycles, c'est un tour de la boucle qui lit IF.

### Effet de la taille des tranches

Ces essais sont locaux : la constante a été changée dans une copie de travail, jamais dans le dépôt. Le maximum des allers-retours suit la tranche.

| Tranche | IPCSYNC max | RAM max | FIFO max |
| --- | --- | --- | --- |
| 64 cycles (actuelle) | 76 | 75 | 77 |
| 32 cycles | 47 | 36 | 49 |
| 16 cycles | 32 | 40 | 42 |

Le coût a été mesuré sur Pokémon Perle, en local (la ROM n'est jamais versionnée). Ce sont des instructions par image, comptées par callgrind sur 40 images depuis deux états réels, sans la construction de la machine :

| Tranche | Image 600 | Introduction (3 700) |
| --- | --- | --- |
| 64 cycles | 36,7 M | 48,4 M |
| 32 cycles | 40,5 M (+10 %) | 52,2 M (+8 %) |
| 16 cycles | 48,2 M (+31 %) | 59,8 M (+24 %) |

## Comparer avec une vraie console

1. Télécharger l'artefact `raven-timing-nds` d'une exécution de la CI.
2. Lancer `raven_timing.nds` depuis une carte de développement (flashcard) ou un chargeur de homebrews.
3. Relever l'écran du haut : MIN et MAX de chaque mesure, en cycles de 33 MHz.

La sonde nettoie et invalide dans le cache de l'ARM9 les mots de RAM partagés. Elle reste juste si le chargeur laisse les caches allumés. Les durées dépendent toutefois de l'état des caches : un écart sur la DMA ou sur les boucles d'attente vient du modèle des temps d'accès, pas des tranches.

| Mesure | Cœur (64 cycles) | Console |
| --- | --- | --- |
| IPCSYNC | 17 – 76 | à mesurer |
| RAM | 19 – 75 | à mesurer |
| FIFO IPC | 20 – 77 | à mesurer |
| IF minuteur | 12 | à mesurer |
| DMA 256 mots | 2 703 – 2 704 | à mesurer |

Sur console, il ne doit y avoir aucun effet de tranche. Les allers-retours y donnent le temps de propagation réel. On s'attend à un écart étroit, de l'ordre du minimum du cœur, mais seule la mesure le dira.

La décision sur les tranches dépend de cette mesure :
- **la garder** si les jeux ne remarquent pas l'écart ;
- **la réduire**, au coût indiqué plus haut ;
- **synchroniser les deux CPU à chaque accès partagé.**

## Sources

GBATEK : « DS Inter Process Communication (IPC) », « DS Timers », « DS DMA Transfers », « DS Interrupts ». Aucun code ni aucune donnée d'un autre émulateur n'est repris.
