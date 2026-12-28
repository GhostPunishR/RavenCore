#pragma once

#include "ppu/pixel_format.hpp"

#include <array>
#include <cstdint>

// Lecture des pavés de 8 × 8 texels dans tous les formats du matériel (GBATEK, « 3DS
// GPU Texture Formats »).
namespace ravenemu::n3ds {

enum class TextureFormat : std::uint8_t { rgba8, rgb8, rgb5a1, rgb565, rgba4, la8, hilo8, l8, a8, la4, l4, a4, etc1, etc1a4 };

// Texels d'un pavé, ligne par ligne.
using TexelTile = std::array<Color, 64>;

inline constexpr std::uint32_t largest_tile = 256;

// Octets d'un pavé ; un format inconnu se lit comme le dernier.
[[nodiscard]] constexpr std::uint32_t tile_bytes(TextureFormat format) noexcept {
    constexpr std::array<std::uint16_t, 16> sizes{256, 192, 128, 128, 128, 128, 128, 64, 64, 64, 32, 32, 32, 64, 64, 64};
    return sizes[static_cast<std::size_t>(format) & 15U];
}

void decode_tile(TextureFormat format, const std::uint8_t* bytes, TexelTile& texels) noexcept;

} // namespace ravenemu::n3ds
