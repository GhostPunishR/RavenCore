/*
 * Sonde de temps du cœur NDS, côté ARM9. Écrite pour RavenCore d'après
 * GBATEK, sans libnds. Elle mesure 16 fois chacun, en cycles de 33 MHz lus
 * sur le minuteur 0 de l'ARM9 (F/1) :
 * - l'aller-retour ARM9 -> ARM7 -> ARM9 par IPCSYNC ;
 * - le même aller-retour par un mot de RAM principale ;
 * - le même aller-retour par la FIFO de l'IPC ;
 * - le retard du drapeau d'IRQ (IF) sur le débordement du minuteur 1 ;
 * - la durée d'une copie DMA immédiate de 256 mots.
 * Une seule horloge sert à chaque mesure : un aller-retour ne dépend pas du
 * décalage entre les minuteurs des deux processeurs. Chaque essai commence
 * quelques cycles plus tard que le précédent, pour couvrir les phases.
 *
 * Le minimum et le maximum s'affichent ; toutes les durées restent en RAM
 * principale (timing.h), où le test du cœur les relit. Lancée sur une vraie
 * console, la même ROM donne la référence matérielle.
 */
#include "ds.h"
#include "screen.h"
#include "timing.h"

#define RESULTS ((volatile uint32_t*)TIMING_RESULTS)
#define PING REG32(TIMING_PING)
#define PONG REG32(TIMING_PONG)

enum { DMA_WORDS = 256 };
static uint32_t dma_source[DMA_WORDS];
static uint32_t dma_destination[DMA_WORDS];

static uint16_t now(void) {
    return TM0CNT_L;
}

/* `count` tours de boucle : décale l'essai suivant. */
static void delay(unsigned count) {
    for (volatile unsigned turn = 0; turn < count; ++turn) {
    }
}

static void store(unsigned measure, unsigned sample, uint16_t cycles) {
    RESULTS[2u + measure * TIMING_SAMPLES + sample] = cycles;
}

/* Lignes de 32 octets du cache de données de l'ARM946E-S (CP15, c7) : sans
 * effet si le cache est éteint, comme au démarrage direct. */
static void cache_clean(uint32_t address) {
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(address) : "memory");
}
static void cache_invalidate(uint32_t address) {
    __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" : : "r"(address) : "memory");
}

static uint32_t receive(void) {
    while ((IPCFIFOCNT & FIFO_RECV_EMPTY) != 0) {
    }
    return IPCFIFORECV;
}

/* L'ARM7 entre dans sa boucle d'échos, puis répond TIMING_READY. */
static void command(uint32_t value) {
    IPCFIFOSEND = value;
    while (receive() != TIMING_READY) {
    }
}

static void measure_sync(void) {
    command(TIMING_COMMAND_SYNC);
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        const uint32_t value = (sample & 7u) + 1u; /* jamais la valeur précédente */
        delay(sample);
        const uint16_t start = now();
        IPCSYNC = value << 8u;
        while ((IPCSYNC & 15u) != value) {
        }
        store(MEASURE_SYNC, sample, (uint16_t)(now() - start));
    }
}

static void measure_ram(void) {
    PING = 0;
    cache_clean(TIMING_PING);
    command(TIMING_COMMAND_RAM);
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        delay(sample);
        const uint16_t start = now();
        PING = sample + 1u;
        cache_clean(TIMING_PING);
        do {
            cache_invalidate(TIMING_PONG);
        } while (PONG != sample + 1u);
        store(MEASURE_RAM, sample, (uint16_t)(now() - start));
    }
}

static void measure_fifo(void) {
    command(TIMING_COMMAND_FIFO);
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        delay(sample);
        const uint16_t start = now();
        IPCFIFOSEND = sample;
        (void)receive();
        store(MEASURE_FIFO, sample, (uint16_t)(now() - start));
    }
}

/* Le minuteur 1 (F/1, IRQ demandée, IME éteint) déborde 300 à 405 cycles
 * après son départ ; à la vue du drapeau, son compteur, reparti de son
 * rechargement, donne les cycles écoulés depuis le débordement. */
static void measure_irq_flag(void) {
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        const uint16_t reload = (uint16_t)(0x10000u - 300u - sample * 7u);
        IF = IRQ_TIMER1;
        TM1CNT_L = reload;
        TM1CNT_H = TIMER_ENABLE | TIMER_IRQ;
        while ((IF & IRQ_TIMER1) == 0) {
        }
        const uint16_t count = TM1CNT_L;
        TM1CNT_H = 0;
        IF = IRQ_TIMER1;
        store(MEASURE_IRQ_FLAG, sample, (uint16_t)(count - reload));
    }
}

static void measure_dma(void) {
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        delay(sample);
        DMA3SAD = (uint32_t)(uintptr_t)dma_source;
        DMA3DAD = (uint32_t)(uintptr_t)dma_destination;
        const uint16_t start = now();
        DMA3CNT = 0x84000000u | DMA_WORDS; /* activée, mots de 32 bits, immédiate */
        while ((DMA3CNT & 0x80000000u) != 0) {
        }
        store(MEASURE_DMA, sample, (uint16_t)(now() - start));
    }
}

static void show(Screen screen, unsigned y, const char* name, unsigned measure) {
    uint32_t low = 0xffffffffu, high = 0;
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        const uint32_t cycles = RESULTS[2u + measure * TIMING_SAMPLES + sample];
        if (cycles < low) low = cycles;
        if (cycles > high) high = cycles;
    }
    text_print(screen, 1, y, PALETTE_MUTED, name);
    text_number(screen, 16, y, PALETTE_TEXT, low, 5);
    text_number(screen, 23, y, PALETTE_TEXT, high, 5);
}

int main(void) {
    screens_setup();
    const Screen top = screen_of(0);
    const Screen bottom = screen_of(1);
    text_print(top, 1, 1, PALETTE_ACCENT, "RAVENCORE - TEMPS DU DS");
    text_print(top, 1, 3, PALETTE_MUTED, "MESURE EN COURS...");

    IME = 0;
    IE = 0;
    RESULTS[0] = TIMING_MAGIC;
    RESULTS[1] = 0;
    IPCFIFOCNT = FIFO_ENABLE | FIFO_SEND_CLEAR;
    TM0CNT_L = 0;
    TM0CNT_H = TIMER_ENABLE; /* F/1 : un coup par cycle de 33 MHz */

    measure_sync();
    measure_ram();
    measure_fifo();
    measure_irq_flag();
    measure_dma();
    RESULTS[1] = TIMING_DONE;

    text_print(top, 1, 3, PALETTE_MUTED, "CYCLES DE 33 MHZ   ");
    text_print(top, 16, 5, PALETTE_ACCENT, "MIN");
    text_print(top, 23, 5, PALETTE_ACCENT, "MAX");
    show(top, 7, "IPCSYNC", MEASURE_SYNC);
    show(top, 8, "RAM", MEASURE_RAM);
    show(top, 9, "FIFO IPC", MEASURE_FIFO);
    show(top, 10, "IF MINUTEUR", MEASURE_IRQ_FLAG);
    show(top, 11, "DMA 256 MOTS", MEASURE_DMA);
    text_print(bottom, 1, 1, PALETTE_ACCENT, "16 ESSAIS PAR MESURE");
    text_print(bottom, 1, 3, PALETTE_TEXT, "IPCSYNC RAM FIFO :");
    text_print(bottom, 1, 4, PALETTE_TEXT, "ALLER-RETOUR ARM9-ARM7-ARM9");
    text_print(bottom, 1, 6, PALETTE_TEXT, "IF : RETARD DU DRAPEAU");
    text_print(bottom, 1, 7, PALETTE_TEXT, "SUR LE DEBORDEMENT");
    text_print(bottom, 1, 9, PALETTE_MUTED, "ECRIT POUR RAVENCORE");
    for (;;) {
    }
}
