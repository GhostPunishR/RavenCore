#pragma once

#include "cartridge/file_view.hpp"

#include <string>

namespace ravenemu::libretro {

// Le fichier du jeu, lu morceau par morceau : il pèse jusqu'à 4 Gio. `path` est
// en UTF-8 ; lève FileError si le fichier ne s'ouvre pas.
[[nodiscard]] ravenemu::n3ds::FileView open_game_file(const std::string& path);

} // namespace ravenemu::libretro
