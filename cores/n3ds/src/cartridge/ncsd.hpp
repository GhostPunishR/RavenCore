#pragma once

#include "cartridge/file_view.hpp"

// Image de cartouche .3ds ou .cci (GBATEK, « NCSD Format »).
namespace ravenemu::n3ds {

[[nodiscard]] bool is_ncsd(const FileView& file);
// Première partition : le jeu. Les autres (manuel, mises à jour) ne servent pas.
[[nodiscard]] FileView ncsd_game(const FileView& file);

} // namespace ravenemu::n3ds
