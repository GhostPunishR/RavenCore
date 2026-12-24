#include "ppu/raster/texture_sampler.hpp"

#include <algorithm>

namespace ravenemu::nds {

namespace {

constexpr std::uint32_t texture_mask = 0x7'ffffU;  // 512 Kio

// Coordonnée entière dans la texture : bornée, ou répétée (et retournée une
// fois sur deux). `shift` : log2 de `size`.
int wrap(std::int32_t coordinate, unsigned size, unsigned shift, bool repeat, bool flip) noexcept {
    const auto texel = coordinate >> 4;  // 4 bits de fraction, arrondi vers le bas
    if (!repeat) return std::clamp(texel, 0, static_cast<int>(size) - 1);
    const auto index = texel & static_cast<int>(size - 1);
    const auto odd = ((texel >> shift) & 1) != 0;
    return flip && odd ? static_cast<int>(size) - 1 - index : index;
}

std::uint32_t palette_color(const Vram& vram, std::uint32_t address) noexcept {
    return vram.read(Vram::texture_palette, address, 2) & 0x7fffU;
}

RawTexel paletted(const Vram& vram, std::uint32_t address, std::uint32_t alpha) noexcept {
    return {static_cast<std::uint16_t>(palette_color(vram, address)), static_cast<std::uint8_t>(alpha)};
}

// Mélange de deux couleurs BGR555, composante par composante : (a × wa + b × wb) / 8.
std::uint32_t mix(std::uint32_t a, std::uint32_t b, std::uint32_t weight_a, std::uint32_t weight_b) noexcept {
    std::uint32_t result = 0;
    for (unsigned shift = 0; shift < 15; shift += 5) {
        const auto value = (((a >> shift) & 31U) * weight_a + ((b >> shift) & 31U) * weight_b) / 8U;
        result |= value << shift;
    }
    return result;
}

// Format 5 : blocs de 4 × 4 texels sur 2 bits, et 16 bits d'index de palette
// par bloc dans l'emplacement 1.
RawTexel compressed(const Vram& vram, const TextureView& texture, std::uint32_t x, std::uint32_t y) noexcept {
    const auto block = (y / 4U) * (texture.width / 4U) + x / 4U;
    const auto block_address = (texture.base + block * 4U) & texture_mask;
    const auto bits = vram.read(Vram::texture, block_address, 4);
    const auto texel = (bits >> ((y & 3U) * 8U + (x & 3U) * 2U)) & 3U;
    const auto slot = block_address >> 17U;
    const auto index_address = 0x2'0000U + (block_address & 0x1'ffffU) / 2 + (slot >= 2 ? 0x1'0000U : 0U);
    const auto index = vram.read(Vram::texture, index_address, 2);
    const auto palette = texture.palette_base * 16 + (index & 0x3fffU) * 4;
    const auto mode = index >> 14U;
    const auto color = [&](unsigned entry) { return palette_color(vram, palette + entry * 2); };
    const auto opaque = [](std::uint32_t value) { return RawTexel{static_cast<std::uint16_t>(value), 31}; };
    if (texel < 2 || mode == 2) return opaque(color(texel));
    if (mode == 3) return opaque(texel == 2 ? mix(color(0), color(1), 5, 3) : mix(color(0), color(1), 3, 5));
    if (texel == 3) return {};  // modes 0 et 1 : transparent
    return opaque(mode == 1 ? mix(color(0), color(1), 4, 4) : color(2));
}

} // namespace

TextureView texture_view(std::uint32_t parameters, std::uint32_t palette_base) noexcept {
    TextureView view;
    view.width_shift = 3U + ((parameters >> 20U) & 7U);
    view.height_shift = 3U + ((parameters >> 23U) & 7U);
    view.width = 1U << view.width_shift;
    view.height = 1U << view.height_shift;
    view.repeat_s = (parameters & 0x1'0000U) != 0;
    view.repeat_t = (parameters & 0x2'0000U) != 0;
    view.flip_s = (parameters & 0x4'0000U) != 0;
    view.flip_t = (parameters & 0x8'0000U) != 0;
    view.base = (parameters & 0xffffU) * 8;
    view.format = (parameters >> 26U) & 7U;
    view.color0_transparent = (parameters & 0x2000'0000U) != 0;
    view.palette_base = palette_base;
    return view;
}

Texel sample_texture(const Vram& vram, std::uint32_t parameters, std::uint32_t palette_base, std::int32_t s, std::int32_t t) noexcept {
    return sample_texture(vram, texture_view(parameters, palette_base), s, t);
}

Texel sample_texture(const Vram& vram, const TextureView& texture, std::int32_t s, std::int32_t t) noexcept {
    const auto x = wrap(s, texture.width, texture.width_shift, texture.repeat_s, texture.flip_s);
    const auto y = wrap(t, texture.height, texture.height_shift, texture.repeat_t, texture.flip_t);
    const auto raw = read_texel(vram, texture, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
    return {expand_color(raw.color), raw.alpha};
}

RawTexel read_texel(const Vram& vram, const TextureView& texture, std::uint32_t x, std::uint32_t y) noexcept {
    const auto texel = (y << texture.width_shift) + x;
    const auto byte = [&](std::uint32_t offset) { return vram.read(Vram::texture, (texture.base + offset) & texture_mask, 1); };
    const auto indexed = [&](std::uint32_t index, std::uint32_t palette) {
        return paletted(vram, palette + index * 2, index == 0 && texture.color0_transparent ? 0 : 31);
    };
    switch (texture.format) {
    case 1: {
        const auto value = byte(texel);
        return paletted(vram, texture.palette_base * 16 + (value & 31U) * 2, a3i5_alpha(value));
    }
    case 2: return indexed((byte(texel / 4) >> ((texel & 3U) * 2)) & 3U, texture.palette_base * 8);
    case 3: return indexed((byte(texel / 2) >> ((texel & 1U) * 4)) & 15U, texture.palette_base * 16);
    case 4: return indexed(byte(texel), texture.palette_base * 16);
    case 5: return compressed(vram, texture, x, y);
    case 6: {
        const auto value = byte(texel);
        return paletted(vram, texture.palette_base * 16 + (value & 7U) * 2, value >> 3U);
    }
    case 7: {  // direct : bit 15, alpha de 1 bit
        const auto value = vram.read(Vram::texture, (texture.base + texel * 2) & texture_mask, 2);
        return {static_cast<std::uint16_t>(value & 0x7fffU), static_cast<std::uint8_t>((value & 0x8000U) != 0 ? 31 : 0)};
    }
    default: return {0x7fff, 31};  // pas de texture : blanc opaque
    }
}

} // namespace ravenemu::nds
