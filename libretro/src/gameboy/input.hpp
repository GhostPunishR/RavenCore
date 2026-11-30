#pragma once

#include "gameboy/adapter.hpp"

// Manette (boutons et stick gauche de chaque port), vibration et description
// des commandes au frontend.
namespace ravenemu::libretro {

void update_rumble();
void set_input_descriptors();
void read_controller(Player& player, unsigned port);

} // namespace ravenemu::libretro
