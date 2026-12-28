#pragma once

#include "input/controls.hpp"
#include "n3ds/screens.hpp"

// La manette et le pointeur du frontend, en commandes de la 3DS.
namespace ravenemu::libretro::n3ds_input {

void announce();
[[nodiscard]] ravenemu::n3ds::Controls read(const Screens& screens);

} // namespace ravenemu::libretro::n3ds_input
