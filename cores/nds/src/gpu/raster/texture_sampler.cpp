#include "gpu/raster/texture_sampler.hpp"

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

Texel paletted(const Vram& vram, std::uint32_t address, std::uint8_t alpha) noexcept {
    return {expand_color(palette_color(vram, address)), alpha};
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
Texel compressed(const Vram& vram, std::uint32_t base, unsigned width, int x, int y, std::uint32_t palette_base) noexcept {
    const auto block = static_cast<std::uint32_t>((y / 4) * static_cast<int>(width / 4) + x / 4);
    const auto block_address = (base + block * 4) & texture_mask;
    const auto bits = vram.read(Vram::texture, block_address, 4);
    const auto texel = (bits >> static_cast<unsigned>((y & 3) * 8 + (x & 3) * 2)) & 3U;
    const auto slot = block_address >> 17U;
    const auto index_address = 0x2'0000U + (block_address & 0x1'ffffU) / 2 + (slot >= 2 ? 0x1'0000U : 0U);
    const auto index = vram.read(Vram::texture, index_address, 2);
    const auto palette = palette_base * 16 + (index & 0x3fffU) * 4;
    const auto mode = index >> 14U;
    const auto color = [&](unsigned entry) { return palette_color(vram, palette + entry * 2); };
    if (texel < 2) return {expand_color(color(texel)), 31};
    if (mode == 2) return {expand_color(color(texel)), 31};
    if (mode == 3) return {expand_color(texel == 2 ? mix(color(0), color(1), 5, 3) : mix(color(0), color(1), 3, 5)), 31};
    if (texel == 3) return {};  // modes 0 et 1 : transparent
    return {expand_color(mode == 1 ? mix(color(0), color(1), 4, 4) : color(2)), 31};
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
    const auto width = texture.width;
    const auto x = wrap(s, width, texture.width_shift, texture.repeat_s, texture.flip_s);
    const auto y = wrap(t, texture.height, texture.height_shift, texture.repeat_t, texture.flip_t);
    const auto base = texture.base;
    const auto palette_base = texture.palette_base;
    const auto texel = static_cast<std::uint32_t>(y) * width + static_cast<std::uint32_t>(x);
    const auto byte = [&](std::uint32_t offset) { return vram.read(Vram::texture, (base + offset) & texture_mask, 1); };
    const auto color0_transparent = texture.color0_transparent;
    const auto indexed = [&](std::uint32_t index, std::uint32_t palette) {
        return paletted(vram, palette + index * 2, index == 0 && color0_transparent ? 0 : 31);
    };
    switch (texture.format) {
    case 1: {  // A3I5 : alpha de 3 bits, étendu à 5 : A × 4 + A / 2
        const auto value = byte(texel);
        const auto alpha = value >> 5U;
        return paletted(vram, palette_base * 16 + (value & 31U) * 2, static_cast<std::uint8_t>(alpha * 4 + alpha / 2));
    }
    case 2: return indexed((byte(texel / 4) >> ((texel & 3U) * 2)) & 3U, palette_base * 8);
    case 3: return indexed((byte(texel / 2) >> ((texel & 1U) * 4)) & 15U, palette_base * 16);
    case 4: return indexed(byte(texel), palette_base * 16);
    case 5: return compressed(vram, base, width, x, y, palette_base);
    case 6: {  // A5I3
        const auto value = byte(texel);
        return paletted(vram, palette_base * 16 + (value & 7U) * 2, static_cast<std::uint8_t>(value >> 3U));
    }
    case 7: {  // direct : bit 15, alpha de 1 bit
        const auto value = vram.read(Vram::texture, (base + texel * 2) & texture_mask, 2);
        return {expand_color(value), static_cast<std::uint8_t>((value & 0x8000U) != 0 ? 31 : 0)};
    }
    default: return {{63, 63, 63}, 31};  // pas de texture : blanc opaque
    }
}

} // namespace ravenemu::nds
