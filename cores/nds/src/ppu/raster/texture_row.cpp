#include "ppu/raster/texture_row.hpp"

#include "memory/memory.hpp"

#include <algorithm>

namespace ravenemu::nds {

namespace {

// Coordonnées entières d'une ligne dans la texture : bornées, ou répétées et
// retournées une fois sur deux (retourner, c'est inverser tous les bits).
void wrap_row(const std::array<std::int32_t, render_width>& coordinates, unsigned size, unsigned shift, bool repeat, bool flip,
              std::array<std::uint32_t, render_width>& out, unsigned begin, unsigned end) noexcept {
    const auto last = static_cast<std::int32_t>(size) - 1;
    if (!repeat) {
        for (auto index = begin; index < end; ++index)
            out[index] = static_cast<std::uint32_t>(std::clamp(coordinates[index] >> 4, 0, last));
        return;
    }
    if (!flip) {
        for (auto index = begin; index < end; ++index) out[index] = static_cast<std::uint32_t>((coordinates[index] >> 4) & last);
        return;
    }
    for (auto index = begin; index < end; ++index) {
        const auto texel = coordinates[index] >> 4;
        const auto odd = -((texel >> shift) & 1);
        out[index] = static_cast<std::uint32_t>((texel ^ odd) & last);
    }
}

// Octets d'une texture de `texels` points, et de sa palette, par format ; 0 pour
// ceux que lit toujours read_texel.
struct Sizes {
    std::uint32_t texels;
    std::uint32_t palette;
};
constexpr Sizes direct_sizes(unsigned format, std::uint32_t texels) noexcept {
    switch (format) {
    case 1: return {texels, 64};
    case 2: return {texels / 4, 8};
    case 3: return {texels / 2, 32};
    case 4: return {texels, 512};
    case 6: return {texels, 16};
    case 7: return {texels * 2, 0};
    default: return {0, 0};
    }
}

} // namespace

void TextureRow::select(const Vram& vram, const TextureView& texture) noexcept {
    vram_ = &vram;
    texture_ = texture;
    texels_ = nullptr;
    palette_ = nullptr;
    const auto sizes = direct_sizes(texture.format, texture.width * texture.height);
    if (sizes.texels == 0) return;
    if (sizes.palette != 0) {
        palette_ = vram.direct(Vram::texture_palette, texture.palette_base * (texture.format == 2 ? 8U : 16U), sizes.palette);
        if (palette_ == nullptr) return;
    }
    texels_ = vram.direct(Vram::texture, texture.base, sizes.texels);
}

template <typename Read>
void TextureRow::read_each(const std::array<std::uint8_t, render_width>& wanted, unsigned begin, unsigned end, Read one) noexcept {
    for (auto index = begin; index < end; ++index) {
        if (wanted[index] == 0) continue;
        const RawTexel texel = one(column_[index], line_[index]);
        color[index] = texel.color;
        alpha[index] = texel.alpha;
    }
}

void TextureRow::read(const std::array<std::int32_t, render_width>& s, const std::array<std::int32_t, render_width>& t,
                      const std::array<std::uint8_t, render_width>& wanted, unsigned begin, unsigned end) noexcept {
    if (texture_.format == 0) {
        std::fill(color.begin() + begin, color.begin() + end, std::uint16_t{0x7fff});
        std::fill(alpha.begin() + begin, alpha.begin() + end, std::uint8_t{31});
        return;
    }
    wrap_row(s, texture_.width, texture_.width_shift, texture_.repeat_s, texture_.flip_s, column_, begin, end);
    wrap_row(t, texture_.height, texture_.height_shift, texture_.repeat_t, texture_.flip_t, line_, begin, end);
    if (texels_ != nullptr) return read_direct(wanted, begin, end);
    // Le texel précédent resservi : deux points voisins tombent souvent sur le même.
    RawTexel texel;
    auto at = ~std::uint64_t{0};
    read_each(wanted, begin, end, [&](std::uint32_t x, std::uint32_t y) {
        const auto place = (std::uint64_t{y} << 32U) | x;
        if (place != at) texel = read_texel(*vram_, texture_, x, y);
        at = place;
        return texel;
    });
}

void TextureRow::read_direct(const std::array<std::uint8_t, render_width>& wanted, unsigned begin, unsigned end) noexcept {
    const auto* const texels = texels_;
    const auto* const palette = palette_;
    const auto shift = texture_.width_shift;
    const auto first_alpha = texture_.color0_transparent ? 0U : 31U;
    const auto entry = [palette](std::uint32_t index, std::uint32_t opacity) {
        return RawTexel{static_cast<std::uint16_t>(load<2>(palette + index * 2) & 0x7fffU), static_cast<std::uint8_t>(opacity)};
    };
    const auto indexed = [=](std::uint32_t index) { return entry(index, index == 0 ? first_alpha : 31U); };
    switch (texture_.format) {
    case 1:
        return read_each(wanted, begin, end, [=](std::uint32_t x, std::uint32_t y) {
            const std::uint32_t value = texels[(y << shift) + x];
            return entry(value & 31U, a3i5_alpha(value));
        });
    case 2:
        return read_each(wanted, begin, end, [=](std::uint32_t x, std::uint32_t y) {
            return indexed((std::uint32_t{texels[((y << shift) + x) / 4]} >> ((x & 3U) * 2)) & 3U);
        });
    case 3:
        return read_each(wanted, begin, end, [=](std::uint32_t x, std::uint32_t y) {
            return indexed((std::uint32_t{texels[((y << shift) + x) / 2]} >> ((x & 1U) * 4)) & 15U);
        });
    case 4: return read_each(wanted, begin, end, [=](std::uint32_t x, std::uint32_t y) { return indexed(texels[(y << shift) + x]); });
    case 6:
        return read_each(wanted, begin, end, [=](std::uint32_t x, std::uint32_t y) {
            const std::uint32_t value = texels[(y << shift) + x];
            return entry(value & 7U, value >> 3U);
        });
    default:
        return read_each(wanted, begin, end, [=](std::uint32_t x, std::uint32_t y) {
            const auto value = load<2>(texels + ((y << shift) + x) * 2);
            return RawTexel{static_cast<std::uint16_t>(value & 0x7fffU), static_cast<std::uint8_t>((value & 0x8000U) != 0 ? 31 : 0)};
        });
    }
}

} // namespace ravenemu::nds
