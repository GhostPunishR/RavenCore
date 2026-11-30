#pragma once

// L'adaptateur Libretro de RavenGBC (Game Boy Color et Game Boy) et de
// RavenGBA (Game Boy Advance) : un même code, compilé une fois par cœur avec
// RAVENEMU_LIBRETRO_GBC ou RAVENEMU_LIBRETRO_GBA. Cet en-tête tient la
// session : les consoles chargées, leur câble et ce que chaque cœur annonce.
// Ses composants : options, capteurs, manette, image, son, succès, codes de
// triche, jeu (chargement et sauvegardes), et l'interface C (libretro.cpp).
#include "common/frontend.hpp"

#include <libretro.h>
#include <ravenemu/core.hpp>
#if !defined(RAVENEMU_LIBRETRO_GBC) && !defined(RAVENEMU_LIBRETRO_GBA)
#error "Choose exactly one Libretro core"
#endif

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace ravenemu::libretro {

// The frontend accepts a null frame: the previous image is shown again.
inline bool can_dupe = false;
inline bool run_error_logged = false;

// One console: its ROM, the battery copy the frontend persists, its image.
// A game loaded alone has one; the "link" subsystem two, joined by a link
// cable. Player 1 comes first: on the left, heard, and the one RetroAchievements
// and the cheats see. Player i reads the controller on port i.
struct Player {
    std::unique_ptr<ravenemu::Core> core;
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> save_ram, initial_save_ram;
    std::vector<std::int32_t> native_frame;
    bool pending_save_import = false;
    bool rumble_on = false;
    // Sensors of the cartridge, driven by the player's left analog stick, and
    // for player 1 by the device's own sensors.
    ravenemu::CartridgeSensors sensors{};
};
inline std::vector<Player> players;
// Built after the consoles and destroyed before them.
inline std::unique_ptr<ravenemu::LinkCable> cable;
inline ravenemu::Core* core = nullptr;  // player 1's, while a game is loaded
inline std::vector<std::uint32_t> output_frame;  // the players side by side
inline std::size_t state_capacity = 0;
inline retro_set_rumble_state_t rumble_cb = nullptr;

// The "link" subsystem: two games joined by a link cable, each with its own
// save, which RetroArch names after that game's ROM.
constexpr unsigned link_subsystem = 1;
constexpr unsigned link_save_ram = 0x101;  // memory type of player 1's save, then player 2's

#if defined(RAVENEMU_LIBRETRO_GBC)
// The Game Boy Color core, which runs the Game Boy's games too, one engine:
// the console a game runs on is chosen when it loads (see hardware_for).
constexpr const char* label = "RavenGBC";
constexpr const char* name = "RavenGBC";
constexpr const char* extensions = "gb|gbc|sgb";
constexpr unsigned width = 160, height = 144;
constexpr double fps = 4'194'304.0 / 70'224.0;
#define RAVENEMU_OPTION(name) "ravenemu_gbc_" name
#else
constexpr const char* label = "RavenGBA";
constexpr const char* name = "RavenGBA";
constexpr const char* extensions = "gba";
constexpr unsigned width = 240, height = 160;
constexpr double fps = 16'777'216.0 / 280'896.0;
#define RAVENEMU_OPTION(name) "ravenemu_gba_" name
#endif

} // namespace ravenemu::libretro
