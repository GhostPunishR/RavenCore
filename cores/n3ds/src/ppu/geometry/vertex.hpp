#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Sommet qui sort des programmes : chaque composante a le numéro que lui donne le
// registre de correspondance des sorties (GBATEK, « GPUREG_SH_OUTMAP »).
namespace ravenemu::n3ds {

namespace semantic {
inline constexpr std::size_t position = 0x00;    // x, y, z, w
inline constexpr std::size_t normal_frame = 0x04;  // quaternion
inline constexpr std::size_t color = 0x08;       // r, v, b, a
inline constexpr std::size_t texture_0 = 0x0c;
inline constexpr std::size_t texture_1 = 0x0e;
inline constexpr std::size_t texture_0_depth = 0x10;
inline constexpr std::size_t view = 0x12;        // x, y, z
inline constexpr std::size_t texture_2 = 0x16;
inline constexpr std::size_t count = 0x18;
} // namespace semantic

using Vertex = std::array<float, semantic::count>;

} // namespace ravenemu::n3ds
