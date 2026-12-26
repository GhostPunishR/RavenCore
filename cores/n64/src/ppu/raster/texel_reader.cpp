#include "ppu/raster/texel_reader.hpp"

namespace ravenemu::n64 {

namespace {

[[nodiscard]] constexpr PackedTexel pack(std::uint32_t red, std::uint32_t green, std::uint32_t blue, std::uint32_t alpha) noexcept {
    return (red << 24U) | (green << 16U) | (blue << 8U) | alpha;
}
[[nodiscard]] constexpr PackedTexel gray(std::uint32_t intensity, std::uint32_t alpha) noexcept {
    return pack(intensity, intensity, intensity, alpha);
}
// Étale cinq, quatre ou trois bits sur huit en répétant ceux de poids fort.
[[nodiscard]] constexpr std::uint32_t widen5(std::uint32_t value) noexcept { return (value << 3U) | (value >> 2U); }
[[nodiscard]] constexpr std::uint32_t widen4(std::uint32_t value) noexcept { return value * 0x11U; }
[[nodiscard]] constexpr std::uint32_t widen3(std::uint32_t value) noexcept { return (value << 5U) | (value << 2U) | (value >> 1U); }

[[nodiscard]] constexpr PackedTexel from_rgba16(std::uint32_t color) noexcept {
    return pack(widen5(color >> 11U), widen5((color >> 6U) & 0x1FU), widen5((color >> 1U) & 0x1FU), (color & 1U) != 0 ? 0xFFU : 0U);
}
[[nodiscard]] constexpr PackedTexel from_ia16(std::uint32_t color) noexcept { return gray(color >> 8U, color & 0xFFU); }

// Un point de `tile` : la ligne donne l'adresse, une ligne impaire a ses mots
// de 32 bits échangés.
struct Position {
    std::uint32_t line; // adresse du début de la ligne
    std::uint32_t swap; // 4 sur une ligne impaire
    std::uint32_t s;
};

[[nodiscard]] std::uint32_t nibble(const TextureMemory& memory, const Position& at, std::uint32_t limit) noexcept {
    const std::uint32_t both = memory.byte(((at.line + at.s / 2U) ^ at.swap) & limit);
    return (at.s & 1U) != 0 ? both & 0x0FU : both >> 4U;
}
[[nodiscard]] std::uint32_t byte(const TextureMemory& memory, const Position& at, std::uint32_t limit) noexcept {
    return memory.byte(((at.line + at.s) ^ at.swap) & limit);
}
[[nodiscard]] std::uint32_t half(const TextureMemory& memory, const Position& at, std::uint32_t limit) noexcept {
    return memory.half(((at.line + at.s * 2U) ^ at.swap) & limit);
}

constexpr std::uint32_t whole = TextureMemory::size - 1U;
constexpr std::uint32_t lower = TextureMemory::upper_half - 1U;

struct Rgba16 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        return from_rgba16(half(memory, at, whole));
    }
};
struct Rgba32 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        const std::uint32_t address = ((at.line + at.s * 2U) ^ at.swap) & lower;
        return (std::uint32_t{memory.half(address)} << 16U) | memory.half(address + TextureMemory::upper_half);
    }
};
struct Yuv16 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        // Deux points voisins partagent leurs couleurs, U et V.
        const std::uint32_t chroma = ((at.line + (at.s & ~1U)) ^ at.swap) & lower;
        const std::uint32_t luma = memory.byte((((at.line + at.s) ^ at.swap) & lower) + TextureMemory::upper_half);
        return pack(memory.byte(chroma), memory.byte(chroma + 1U), luma, luma);
    }
};
struct Ia16 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        return from_ia16(half(memory, at, whole));
    }
};
struct Raw16 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        const std::uint32_t both = half(memory, at, whole);
        return (both << 16U) | both;
    }
};
struct Ia8 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        const std::uint32_t both = byte(memory, at, whole);
        return gray(widen4(both >> 4U), widen4(both & 0x0FU));
    }
};
struct Raw8 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        const std::uint32_t value = byte(memory, at, whole);
        return gray(value, value);
    }
};
struct Ia4 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        const std::uint32_t both = nibble(memory, at, whole);
        return gray(widen3(both >> 1U), (both & 1U) != 0 ? 0xFFU : 0U);
    }
};
struct Raw4 {
    static PackedTexel read(const TextureMemory& memory, const Tile&, const Position& at) noexcept {
        const std::uint32_t value = widen4(nibble(memory, at, whole));
        return gray(value, value);
    }
};
struct Indexed4 { // sans palette : le numéro complet sert de gris
    static PackedTexel read(const TextureMemory& memory, const Tile& tile, const Position& at) noexcept {
        const std::uint32_t value = (std::uint32_t{tile.palette} << 4U) | nibble(memory, at, whole);
        return gray(value, value);
    }
};

// Avec une palette, elle s'applique à tous les formats : le numéro de couleur
// est le nibble, l'octet, ou l'octet de poids fort du point.
template <TexelSize Size, bool Intensity>
struct Palette {
    static PackedTexel read(const TextureMemory& memory, const Tile& tile, const Position& at) noexcept {
        std::uint32_t index = 0;
        if constexpr (Size == TexelSize::bits4) {
            index = (std::uint32_t{tile.palette} << 4U) | nibble(memory, at, lower);
        } else if constexpr (Size == TexelSize::bits8) {
            index = byte(memory, at, lower);
        } else {
            index = half(memory, at, lower) >> 8U;
        }
        const std::uint32_t color = memory.palette_entry(index);
        return Intensity ? from_ia16(color) : from_rgba16(color);
    }
};

template <class Format>
void read_texels(const TextureMemory& memory, const Tile& tile, const Lane<std::int32_t>& s, const Lane<std::int32_t>& t, std::size_t count,
                 Lane<PackedTexel>& texels) noexcept {
    const std::uint32_t address = tile.address;
    const std::uint32_t pitch = tile.pitch;
    for (std::size_t i = 0; i < count; ++i) {
        const auto row = static_cast<std::uint32_t>(t[i]);
        texels[i] = Format::read(memory, tile, {address + row * pitch, (row & 1U) << 2U, static_cast<std::uint32_t>(s[i])});
    }
}

template <bool Intensity>
[[nodiscard]] TexelReader palette_reader(TexelSize size) noexcept {
    switch (size) {
    case TexelSize::bits4: return read_texels<Palette<TexelSize::bits4, Intensity>>;
    case TexelSize::bits8: return read_texels<Palette<TexelSize::bits8, Intensity>>;
    default: return read_texels<Palette<TexelSize::bits16, Intensity>>;
    }
}

} // namespace

TexelReader select_texel_reader(const Tile& tile, const RenderModes& modes) noexcept {
    if (modes.palette) return modes.intensity_palette ? palette_reader<true>(tile.size) : palette_reader<false>(tile.size);
    switch (tile.size) {
    case TexelSize::bits4:
        if (tile.format == TexelFormat::intensity_alpha) return read_texels<Ia4>;
        return tile.format == TexelFormat::indexed ? read_texels<Indexed4> : read_texels<Raw4>;
    case TexelSize::bits8: return tile.format == TexelFormat::intensity_alpha ? read_texels<Ia8> : read_texels<Raw8>;
    case TexelSize::bits16:
        switch (tile.format) {
        case TexelFormat::rgba: return read_texels<Rgba16>;
        case TexelFormat::yuv: return read_texels<Yuv16>;
        case TexelFormat::intensity_alpha: return read_texels<Ia16>;
        default: return read_texels<Raw16>;
        }
    default: return read_texels<Rgba32>;
    }
}

} // namespace ravenemu::n64
