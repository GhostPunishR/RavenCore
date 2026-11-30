#include "gameboy/cheats.hpp"

namespace ravenemu::libretro {

void apply_cheats() {
    if (!core) return;
    std::vector<ravenemu::Cheat> active;
    for (const auto& cheat : cheats)
        if (cheat) active.push_back(*cheat);
    core->set_cheats(active);
}

} // namespace ravenemu::libretro
