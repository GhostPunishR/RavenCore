#pragma once

#include <array>
#include <cstdint>

// Ordre des pixels dans les textures et les tampons du processeur graphique : des
// pavés de 8 × 8, rangés de gauche à droite puis de haut en bas, dont les pixels
// suivent une courbe en Z (GBATEK, « 3DS Video Texture Swizzling »). Un mode à part
// emploie des pavés de 32 × 32.
namespace ravenemu::n3ds {

namespace tiling {

// Écarte les cinq bits d'une coordonnée : abcde devient a0b0c0d0e.
inline constexpr auto spread = [] {
    std::array<std::uint16_t, 32> table{};
    for (std::uint32_t value = 0; value < table.size(); ++value)
        for (std::uint32_t bit = 0; bit < 5; ++bit)
            table[value] = static_cast<std::uint16_t>(table[value] | (value >> bit & 1U) << (2U * bit));
    return table;
}();

// Rang d'un pixel dans son pavé de 8 × 8.
[[nodiscard]] constexpr std::uint32_t in_tile(std::uint32_t x, std::uint32_t y) noexcept {
    return spread[x & 7U] | std::uint32_t{spread[y & 7U]} << 1U;
}

} // namespace tiling

// Rangement d'une image de `width` pixels de large.
struct TiledLayout {
    std::uint32_t width{};
    bool large_blocks{};

    [[nodiscard]] constexpr std::uint32_t index(std::uint32_t x, std::uint32_t y) const noexcept {
        if (!large_blocks) return (y & ~7U) * width + (x & ~7U) * 8U + tiling::in_tile(x, y);
        return (y & ~31U) * width + (x & ~31U) * 32U + tiling::spread[x & 31U] + std::uint32_t{tiling::spread[y & 31U]} * 2U;
    }
};
struct LinearLayout {
    std::uint32_t width{};
    [[nodiscard]] constexpr std::uint32_t index(std::uint32_t x, std::uint32_t y) const noexcept { return y * width + x; }
};

} // namespace ravenemu::n3ds
