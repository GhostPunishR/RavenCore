#pragma once

#include <cstdint>

// Boutons du DS (GBATEK, « GBA Keypad Input », « DS Keypad », « EXTKEYIN ») :
// A, B, Select, Start, la croix, R et L dans KEYINPUT (0x04000130, lu par les
// deux CPU), X, Y et Debug dans EXTKEYIN (0x04000136, ARM7), 0 = appuyé.
// KEYCNT (0x04000132, un par CPU) demande l'IRQ 12 quand un des boutons
// choisis est appuyé (bit 15 à 0, OU) ou tous (bit 15 à 1, ET), si le bit 14
// le permet.
// Choix de RavenCore, faute de détail dans GBATEK : la condition est
// vérifiée quand les boutons ou KEYCNT changent (une IRQ par changement, pas
// en continu tant qu'un bouton reste appuyé) ; en ET, aucun bouton choisi ne
// demande rien.
namespace ravenemu::nds {

enum class Button { a, b, select, start, right, left, up, down, r, l, x, y, debug };

// Bit du bouton : 0 à 9 dans KEYINPUT ; X, Y et Debug, bits 0, 1 et 3
// d'EXTKEYIN, notés 16, 17 et 19.
constexpr unsigned button_bit(Button button) noexcept {
    switch (button) {
    case Button::x: return 16;
    case Button::y: return 17;
    case Button::debug: return 19;
    default: return static_cast<unsigned>(button);
    }
}

// KEYCNT `control` et KEYINPUT `keys` (0 = appuyé) : l'IRQ 12 est-elle demandée ?
constexpr bool keypad_interrupt(std::uint32_t keys, std::uint32_t control) noexcept {
    if ((control & 0x4000U) == 0) return false;
    const auto selected = control & 0x3ffU;
    const auto pressed = ~keys & selected;
    if ((control & 0x8000U) != 0) return selected != 0 && pressed == selected;
    return pressed != 0;
}

} // namespace ravenemu::nds
