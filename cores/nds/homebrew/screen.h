#ifndef RAVENCORE_HOMEBREW_SCREEN_H
#define RAVENCORE_HOMEBREW_SCREEN_H

#include "text.h"

/* Palettes du texte : couleurs de RavenEmu. */
enum { PALETTE_TEXT = 0, PALETTE_ACCENT = 1, PALETTE_MUTED = 2 };

/* Allume l'écran et les deux moteurs 2D (A en haut), chacun avec un fond
 * texte BG0, la police et les palettes, vidé. */
void screens_setup(void);
/* Fond texte du moteur 0 (A, écran du haut) ou 1 (B, écran du bas). */
Screen screen_of(unsigned engine);

#endif
