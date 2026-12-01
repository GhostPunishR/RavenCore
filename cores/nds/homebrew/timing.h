/*
 * Sonde de temps du cœur NDS (raven_timing.nds) : protocole entre l'ARM9 et
 * l'ARM7, et place des résultats en RAM principale. Partagé avec le test du
 * cœur, qui relit les résultats.
 */
#ifndef RAVENCORE_HOMEBREW_TIMING_H
#define RAVENCORE_HOMEBREW_TIMING_H

/* Résultats : la signature, la fin des mesures, puis TIMING_SAMPLES durées
 * par mesure, en cycles de 33 MHz, dans l'ordre des mesures. */
#define TIMING_RESULTS 0x02300000u
#define TIMING_MAGIC 0x4d495452u /* « RTIM » */
#define TIMING_DONE 0x454e4f44u  /* « DONE » */
#define TIMING_SAMPLES 16u
#define TIMING_MEASURES 5u

/* Mesures : allers-retours ARM9 -> ARM7 -> ARM9 par IPCSYNC, par un mot de
 * RAM principale et par la FIFO de l'IPC ; retard du drapeau d'IRQ (IF) sur
 * le débordement d'un minuteur ; copie DMA immédiate de 256 mots. */
#define MEASURE_SYNC 0u
#define MEASURE_RAM 1u
#define MEASURE_FIFO 2u
#define MEASURE_IRQ_FLAG 3u
#define MEASURE_DMA 4u

/* Mots de RAM principale de l'aller-retour : l'ARM9 écrit PING, l'ARM7
 * répond dans PONG. Chacun sur sa propre ligne de cache de 32 octets. */
#define TIMING_PING 0x02310000u
#define TIMING_PONG 0x02310020u

/* Commandes de l'ARM9 par la FIFO ; l'ARM7 répond TIMING_READY, puis
 * renvoie TIMING_SAMPLES échos. */
#define TIMING_COMMAND_SYNC 0x53000001u
#define TIMING_COMMAND_RAM 0x53000002u
#define TIMING_COMMAND_FIFO 0x53000003u
#define TIMING_READY 0x52000000u

#endif
