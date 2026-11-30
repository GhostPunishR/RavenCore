#pragma once

#include "gameboy/adapter.hpp"

#include <cstdint>
#include <span>
#include <vector>

// Jeu chargé : création de chaque console (boot ROM, BIOS), chargement des
// joueurs, sauvegardes de la batterie (SAVE_RAM) et retrait du jeu.
namespace ravenemu::libretro {

std::unique_ptr<ravenemu::Core> new_core(std::span<const std::uint8_t> rom);
void update_save_ram();
void import_save_ram_once();
void clear_game();
bool load_players(std::span<const retro_game_info> games);
std::vector<std::uint8_t>* save_ram_of(unsigned id);

} // namespace ravenemu::libretro
