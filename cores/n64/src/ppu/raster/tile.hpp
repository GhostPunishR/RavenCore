#pragma once

#include <cstdint>

// Un descripteur de texture (SET_TILE et SET_TILE_SIZE) : où elle est dans la
// mémoire de textures, son format, et ce que devient une coordonnée hors
// d'elle.
namespace ravenemu::n64 {

enum class TexelFormat : std::uint8_t { rgba, yuv, indexed, intensity_alpha, intensity };
enum class TexelSize : std::uint8_t { bits4, bits8, bits16, bits32 };

// Une commande code le format sur trois bits et la taille sur deux.
[[nodiscard]] constexpr bool is_coded(TexelFormat format, TexelSize size) noexcept {
    return static_cast<unsigned>(format) <= 7 && size <= TexelSize::bits32;
}

struct TileAxis {
    bool clamp = false;
    bool mirror = false;
    std::uint8_t mask = 0;  // bits gardés de la coordonnée, 0 pour aucun
    std::uint8_t shift = 0; // 0 à 10 : division, 11 à 15 : multiplication par 2^(16 - n)
    std::uint16_t low = 0;  // bornes en 10.2
    std::uint16_t high = 0;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(clamp, mirror, mask, shift, low, high);
        archive.require(mask <= 15 && shift <= 15 && low <= 0xFFF && high <= 0xFFF);
    }
};

struct Tile {
    TexelFormat format = TexelFormat::rgba;
    TexelSize size = TexelSize::bits4;
    std::uint16_t pitch = 0;   // octets par ligne
    std::uint16_t address = 0; // octet dans la mémoire de textures
    std::uint8_t palette = 0;
    TileAxis s;
    TileAxis t;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(format, size, pitch, address, palette, s, t);
        archive.require(is_coded(format, size) && pitch < 4096 && address < 4096 && ((pitch | address) & 7U) == 0 && palette <= 15);
    }
};

// L'image désignée par SET_TEXTURE_IMAGE, SET_COLOR_IMAGE ou SET_Z_IMAGE.
struct ImageDescriptor {
    TexelFormat format = TexelFormat::rgba;
    TexelSize size = TexelSize::bits4;
    std::uint32_t width = 1;
    std::uint32_t address = 0;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(format, size, width, address);
        archive.require(is_coded(format, size) && width >= 1 && width <= 1024 && address <= 0x00FFFFFFU);
    }
};

// Octets occupés par `count` points de cette taille.
[[nodiscard]] constexpr std::uint32_t texel_bytes(TexelSize size, std::uint32_t count) noexcept {
    return (count << static_cast<unsigned>(size)) >> 1U;
}

} // namespace ravenemu::n64
