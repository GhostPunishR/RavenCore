#pragma once

#include "gameboy/adapter.hpp"

// Son de la console du joueur 1, retiré de chaque console après chaque image.
namespace ravenemu::libretro {

void refresh_audio(bool deliver);

} // namespace ravenemu::libretro
