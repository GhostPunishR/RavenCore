/* Deux écrans de texte, communs aux homebrews du cœur NDS. */
#include "screen.h"

#include "ds.h"
#include "font.h"

/* Couleurs de RavenEmu en BGR555 : fond #0B0C12, texte #F5F2FF, accent
 * #A78BFA, texte atténué #AAA2BC. */
enum { BACKDROP = 0x0821, TEXT = 0x7fde, ACCENT = 0x7e34, MUTED = 0x5e95 };

/* Carte du fond au bloc de 2 Kio n° 31, tuiles au bloc 0. */
enum { MAP_BLOCK = 31 };

Screen screen_of(unsigned engine) {
    const Screen screen = {BG_VRAM(engine) + MAP_BLOCK * 0x800u / 2u};
    return screen;
}

static void setup_engine(unsigned engine) {
    volatile uint16_t* palette = BG_PALETTE(engine);
    palette[0] = BACKDROP;
    palette[PALETTE_TEXT * 16 + 1] = TEXT;
    palette[PALETTE_ACCENT * 16 + 1] = ACCENT;
    palette[PALETTE_MUTED * 16 + 1] = MUTED;
    font_load(BG_VRAM(engine));
    BG0CNT(engine) = MAP_BLOCK << 8u;
    DISPCNT(engine) = 0x00010100u; /* affichage normal, mode 0, BG0 */
    text_clear(screen_of(engine));
}

void screens_setup(void) {
    POWCNT1 = 0x8203u; /* écran, moteurs A et B ; A sur l'écran du haut */
    VRAMCNT_A = 0x81u; /* banque A : fonds du moteur A */
    VRAMCNT_C = 0x84u; /* banque C : fonds du moteur B */
    setup_engine(0);
    setup_engine(1);
}
