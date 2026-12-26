#include "ppu/raster/rasterizer.hpp"

#include <algorithm>

// Le mode de copie : la texture passe telle quelle dans l'image, sans
// combineur ni mélangeur, par paquets de 64 bits. La coordonnée de texture
// n'avance qu'une fois par paquet.
namespace ravenemu::n64 {

namespace {

// Le point sans conversion : 16 bits, ou 8 bits répétés.
[[nodiscard]] std::uint32_t raw_texel(const TextureMemory& memory, const Tile& tile, bool palette, std::int32_t s, std::int32_t t) noexcept {
    const auto column = static_cast<std::uint32_t>(s);
    const auto row = static_cast<std::uint32_t>(t);
    const std::uint32_t line = tile.address + row * tile.pitch;
    const std::uint32_t swap = (row & 1U) << 2U;
    const std::uint32_t limit = palette ? TextureMemory::upper_half - 1U : TextureMemory::size - 1U;
    switch (tile.size) {
    case TexelSize::bits4: {
        const std::uint32_t both = memory.byte(((line + column / 2U) ^ swap) & limit);
        const std::uint32_t index = (std::uint32_t{tile.palette} << 4U) | ((column & 1U) != 0 ? both & 0x0FU : both >> 4U);
        return palette ? memory.palette_entry(index) : index * 0x101U;
    }
    case TexelSize::bits8: {
        const std::uint32_t index = memory.byte(((line + column) ^ swap) & limit);
        return palette ? memory.palette_entry(index) : index * 0x101U;
    }
    default: {
        const std::uint32_t half = memory.half(((line + column * 2U) ^ swap) & limit);
        return palette ? memory.palette_entry(half >> 8U) : half;
    }
    }
}

} // namespace

void Rasterizer::copy_row(const Primitive& primitive, const EdgeRow& row) noexcept {
    const RenderModes& modes = state_.modes;
    const Tile& tile = state_.tiles[primitive.tile];
    const bool bytes = state_.color_image.size <= TexelSize::bits8;
    const std::int32_t packet = bytes ? 8 : 4;
    // Dans une image à 8 bits, un texel de 16 bits remplit deux points ; une
    // couleur de palette n'y laisse que son octet haut.
    const unsigned halves = bytes && !modes.palette && tile.size >= TexelSize::bits16 ? 1U : 0U;
    const std::uint32_t line = static_cast<std::uint32_t>(row.y) * state_.color_image.width;
    const std::int64_t s_start = primitive.on_major_edge(primitive.texture[0], row.row);
    const std::int64_t t_start = primitive.on_major_edge(primitive.texture[1], row.row);

    // Les paquets se comptent depuis le grand bord, même s'il est hors de la
    // zone de tracé.
    const std::int32_t origin = std::min(row.major_x >> 16, row.first);

    std::int32_t x = row.first;
    while (x <= row.last) {
        const std::int32_t from = x - origin;
        const auto count = static_cast<std::size_t>(std::min(row.last - x + 1, static_cast<std::int32_t>(batch_capacity)));
        TextureCoordinates at;
        for (std::size_t i = 0; i < count; ++i) {
            const std::int32_t point = from + static_cast<std::int32_t>(i);
            const std::int32_t step = point / packet;
            at.s[i] = static_cast<std::int16_t>((s_start + std::int64_t{primitive.texture[0].across} * step) >> 16) + ((point % packet) >> halves) * 32;
            at.t[i] = static_cast<std::int16_t>((t_start + std::int64_t{primitive.texture[1].across} * step) >> 16);
        }
        AxisSamples s;
        AxisSamples t;
        wrap_axis(tile.s, at.s, count, s);
        wrap_axis(tile.t, at.t, count, t);
        for (std::size_t i = 0; i < count; ++i) {
            std::uint32_t texel = raw_texel(textures_, tile, modes.palette, s.first[i], t.first[i]);
            if (bytes) {
                const bool high_byte = modes.palette || (halves != 0 && ((from + static_cast<std::int32_t>(i)) & 1) == 0);
                texel = (high_byte ? texel >> 8U : texel) & 0xFFU;
            }
            // La comparaison d'alpha n'a que le bit d'alpha, ou l'octet entier ;
            // un octet nul est toujours transparent.
            const bool visible = !modes.alpha_compare || (bytes ? texel != 0 && texel >= state_.blend_color.alpha : (texel & 1U) != 0);
            if (visible) image_.write_raw(line + static_cast<std::uint32_t>(x) + static_cast<std::uint32_t>(i), texel);
        }
        x += static_cast<std::int32_t>(count);
    }
}

} // namespace ravenemu::n64
