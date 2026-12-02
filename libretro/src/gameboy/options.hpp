#pragma once

#include "common/core_options.hpp"
#include "gameboy/adapter.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

// Options du cœur, déclarées au frontend et appliquées aux consoles, et les
// réglages qu'elles commandent (teintes, correction LCD, mélange, directions).
namespace ravenemu::libretro {

// Teintes d'un jeu Game Boy, de la plus claire à la plus sombre : le vert de
// l'écran d'origine, ou les gris du Game Boy Pocket (luminance des mêmes
// teintes, comme la palette « Pocket » de RavenEmu Android).
using Shades = std::array<std::uint32_t, 4>;
constexpr Shades dmg_shades{0x00e0f8d0, 0x0088c070, 0x00346856, 0x00081820};
#if defined(RAVENEMU_LIBRETRO_GBC)
constexpr Shades pocket_shades{0x00ececec, 0x00a6a6a6, 0x00565656, 0x00141414};
constexpr Shades gray_shades{0x00ffffff, 0x00aaaaaa, 0x00555555, 0x00000000};
#endif
inline Shades shades = dmg_shades;

// Mélange d'images, après la conversion des couleurs. « Mélange » montre la
// moyenne des deux dernières images : un objet affiché une image sur deux
// reste visible, à moitié. « Rémanence » garde 3/8 de l'image affichée, comme
// un écran LCD lent. L'historique repart à chaque jeu et à chaque changement.
enum class Blending { off, mix, ghosting };
inline Blending blending = Blending::off;
inline std::vector<std::uint32_t> blend_history;
// Haut et bas, ou gauche et droite, ensemble : impossible sur la croix.
inline bool opposing_allowed = false;
// Correction LCD des consoles couleur (video.cpp), choisie par les options.
inline bool lcd_correction = false;

// Les options de RavenGBC ou de RavenGBA (common/core_options.hpp).
void declare_options();
void read_live_options();
void apply_options(ravenemu::Core& machine);
void update_options();

} // namespace ravenemu::libretro
