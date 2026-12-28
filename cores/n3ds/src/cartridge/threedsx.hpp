#pragma once

#include "cartridge/program.hpp"

// Homebrew .3dsx (GBATEK, « Title Homebrew Executables (3DSX) »).
namespace ravenemu::n3ds {

[[nodiscard]] bool is_3dsx(const FileView& file);
// Place le programme à `base` et y ajuste ses adresses.
[[nodiscard]] Program read_3dsx(const FileView& file, std::uint32_t base = code_area_begin);

} // namespace ravenemu::n3ds
