#pragma once

#include "gameboy/adapter.hpp"

// Image envoyée au frontend : les consoles côte à côte, leurs teintes ou la
// correction LCD, puis le mélange d'images choisi.
namespace ravenemu::libretro {

void blend_output();
unsigned output_width();
void refresh_video();

} // namespace ravenemu::libretro
