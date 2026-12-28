#pragma once

#include "common/core_options.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

// Ce que partagent les consoles à deux écrans, RavenNDS et Raven3DS : la
// disposition choisie, l'image donnée au frontend et son pointeur.
namespace ravenemu::libretro {

enum class ScreenLayout { top_bottom, left_right, bottom_top, top_only, bottom_only };

struct ScreenImage {
    const std::uint32_t* pixels;
    unsigned width;
    unsigned height;
};
struct TouchPoint {
    unsigned x;
    unsigned y;
};

// Coordonnée du pointeur (-0x7FFF à 0x7FFF sur l'image) en point de l'image,
// de 0 à size - 1 : 0x10000 pas répartis également entre les points.
[[nodiscard]] constexpr unsigned pointer_axis(int value, unsigned size) {
    const auto shifted = static_cast<std::uint64_t>(std::clamp(value, -0x7fff, 0x7fff) + 0x8000);
    return static_cast<unsigned>((shifted * size) >> 16U);
}

// L'option « Disposition des écrans » : ses choix, et celui du joueur.
[[nodiscard]] std::vector<OptionChoice> screen_layout_choices();
[[nodiscard]] ScreenLayout chosen_screen_layout(const char* key);

} // namespace ravenemu::libretro
