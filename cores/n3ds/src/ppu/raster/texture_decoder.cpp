#include "ppu/raster/texture_decoder.hpp"

#include "ppu/tiling.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

// Rang d'un texel dans le pavé lu, d'après son rang en mémoire.
constexpr auto row_order = [] {
    std::array<std::uint8_t, 64> table{};
    for (std::uint32_t y = 0; y < 8; ++y)
        for (std::uint32_t x = 0; x < 8; ++x) table[tiling::in_tile(x, y)] = static_cast<std::uint8_t>(y * 8U + x);
    return table;
}();

template <class Read>
void decode(TexelTile& texels, Read&& read) noexcept {
    for (std::uint32_t place = 0; place < texels.size(); ++place) texels[row_order[place]] = read(place);
}
template <class Format>
void decode_pixels(const std::uint8_t* bytes, TexelTile& texels) noexcept {
    decode(texels, [bytes](std::uint32_t place) { return Format::read(bytes + place * Format::size); });
}

[[nodiscard]] constexpr Color gray(std::uint8_t light, std::uint8_t alpha) noexcept { return {light, light, light, alpha}; }
[[nodiscard]] std::uint8_t nibble(const std::uint8_t* bytes, std::uint32_t place) noexcept {
    return pixel::from4(static_cast<std::uint32_t>(bytes[place / 2U]) >> (4U * (place & 1U)));
}

// Bloc ETC1 de 4 × 4 texels : deux couleurs, une par moitié, et pour chaque texel un
// écart choisi parmi quatre.
void decode_etc1_block(std::uint64_t block, std::uint64_t alphas, std::uint32_t left, std::uint32_t top, TexelTile& texels) noexcept {
    constexpr std::array<std::array<int, 2>, 8> steps{{{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}}};
    const auto field = [block](unsigned begin, unsigned size) { return static_cast<std::uint32_t>(block >> begin & ((1U << size) - 1U)); };
    const bool stacked = field(32, 1) != 0;
    const bool close = field(33, 1) != 0;
    std::array<std::array<int, 3>, 2> colors{};
    for (unsigned channel = 0; channel < 3; ++channel) {
        const auto begin = 56U - 8U * channel;
        if (close) {
            const auto first = field(begin + 3U, 5);
            const auto offset = static_cast<int>(field(begin, 3) ^ 4U) - 4;
            colors[0][channel] = pixel::from5(first);
            colors[1][channel] = pixel::from5(static_cast<std::uint32_t>(static_cast<int>(first) + offset));
        } else {
            colors[0][channel] = pixel::from4(field(begin + 4U, 4));
            colors[1][channel] = pixel::from4(field(begin, 4));
        }
    }
    const std::array<std::uint32_t, 2> tables{field(37, 3), field(34, 3)};
    for (std::uint32_t place = 0; place < 16; ++place) {
        const auto x = place / 4U;
        const auto y = place % 4U;
        const auto half = (stacked ? y : x) / 2U;
        const auto step = steps[tables[half]][field(place, 1)];
        const auto offset = field(16U + place, 1) != 0 ? -step : step;
        const auto channel = [&](unsigned number) { return static_cast<std::uint8_t>(std::clamp(colors[half][number] + offset, 0, 255)); };
        texels[(top + y) * 8U + left + x] = {channel(0), channel(1), channel(2), pixel::from4(static_cast<std::uint32_t>(alphas >> (4U * place)))};
    }
}

[[nodiscard]] std::uint64_t double_word(const std::uint8_t* bytes) noexcept {
    std::uint64_t value = 0;
    for (unsigned index = 0; index < 8; ++index) value |= std::uint64_t{bytes[index]} << (8U * index);
    return value;
}

void decode_etc1(const std::uint8_t* bytes, bool with_alpha, TexelTile& texels) noexcept {
    for (std::uint32_t block = 0; block < 4; ++block) {
        const auto alphas = with_alpha ? double_word(bytes) : ~std::uint64_t{0};
        if (with_alpha) bytes += 8;
        decode_etc1_block(double_word(bytes), alphas, block % 2U * 4U, block / 2U * 4U, texels);
        bytes += 8;
    }
}

} // namespace

void decode_tile(TextureFormat format, const std::uint8_t* bytes, TexelTile& texels) noexcept {
    switch (format) {
    case TextureFormat::rgba8: return decode_pixels<pixel::Rgba8>(bytes, texels);
    case TextureFormat::rgb8: return decode_pixels<pixel::Rgb8>(bytes, texels);
    case TextureFormat::rgb5a1: return decode_pixels<pixel::Rgb5a1>(bytes, texels);
    case TextureFormat::rgb565: return decode_pixels<pixel::Rgb565>(bytes, texels);
    case TextureFormat::rgba4: return decode_pixels<pixel::Rgba4>(bytes, texels);
    case TextureFormat::la8: return decode(texels, [bytes](std::uint32_t place) { return gray(bytes[2U * place + 1U], bytes[2U * place]); });
    case TextureFormat::hilo8:
        return decode(texels, [bytes](std::uint32_t place) { return Color{bytes[2U * place + 1U], bytes[2U * place], 0, 255}; });
    case TextureFormat::l8: return decode(texels, [bytes](std::uint32_t place) { return gray(bytes[place], 255); });
    case TextureFormat::a8: return decode(texels, [bytes](std::uint32_t place) { return gray(0, bytes[place]); });
    case TextureFormat::la4:
        return decode(texels, [bytes](std::uint32_t place) { return gray(pixel::from4(bytes[place] >> 4U), pixel::from4(bytes[place])); });
    case TextureFormat::l4: return decode(texels, [bytes](std::uint32_t place) { return gray(nibble(bytes, place), 255); });
    case TextureFormat::a4: return decode(texels, [bytes](std::uint32_t place) { return gray(0, nibble(bytes, place)); });
    case TextureFormat::etc1: return decode_etc1(bytes, false, texels);
    default: return decode_etc1(bytes, true, texels);
    }
}

} // namespace ravenemu::n3ds
