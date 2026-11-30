#pragma once

#include "gameboy/adapter.hpp"

#include <optional>
#include <vector>

// Codes de triche du menu du frontend.
namespace ravenemu::libretro {

// Cheats from the frontend's menu, by index. A disabled or refused cheat
// keeps its slot, empty, so that later indexes stay where the frontend put them.
inline std::vector<std::optional<ravenemu::Cheat>> cheats;
constexpr unsigned max_cheats = 1024;

// The engine takes the whole list at once; it runs from the next frame.
void apply_cheats();

} // namespace ravenemu::libretro
