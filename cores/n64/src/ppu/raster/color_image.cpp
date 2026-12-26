#include "ppu/raster/color_image.hpp"

#include <algorithm>

namespace ravenemu::n64 {

// Dans tout ce fichier, le format de l'image se choisit une fois par lot,
// hors des boucles.

void ColorImage::read_coverage(FragmentBatch& batch) const noexcept {
    const auto read = [&batch, this](auto coverage_at) {
        const ImageDescriptor image = image_;
        for (std::size_t i = 0; i < batch.count; ++i) {
            batch.memory_coverage[i] = static_cast<std::uint8_t>(coverage_at(address(image, batch.pixel[i])));
        }
    };
    if (image_.size == TexelSize::bits32) {
        read([&ram = ram_](std::uint32_t at) { return ram.read<std::uint8_t>(at + 3U) >> 5U; });
    } else if (image_.size == TexelSize::bits16 && image_.format == TexelFormat::rgba) {
        read([&ram = ram_](std::uint32_t at) { return ((ram.read<std::uint8_t>(at + 1U) & 1U) << 2U) | ram.hidden(at); });
    } else if (image_.size == TexelSize::bits16) { // une image en niveaux de gris garde un octet d'alpha entier
        read([&ram = ram_](std::uint32_t at) { return ram.read<std::uint8_t>(at + 1U) >> 5U; });
    } else {
        std::fill_n(batch.memory_coverage.begin(), batch.count, std::uint8_t{7});
    }
}

void ColorImage::read_colors(const FragmentBatch& batch, ColorLanes& colors) const noexcept {
    const std::size_t count = batch.count;
    Lane<std::uint32_t> raw;
    const auto split = [&](unsigned red, unsigned green, unsigned blue) { // décalages vers la droite
        for (std::size_t i = 0; i < count; ++i) colors[0][i] = static_cast<std::int16_t>((raw[i] >> red) & 0xFFU);
        for (std::size_t i = 0; i < count; ++i) colors[1][i] = static_cast<std::int16_t>((raw[i] >> green) & 0xFFU);
        for (std::size_t i = 0; i < count; ++i) colors[2][i] = static_cast<std::int16_t>((raw[i] >> blue) & 0xFFU);
    };
    if (image_.size == TexelSize::bits32) {
        for (std::size_t i = 0; i < count; ++i) raw[i] = ram_.read<std::uint32_t>(address(image_, batch.pixel[i]));
        split(24, 16, 8);
    } else if (image_.size == TexelSize::bits16) {
        for (std::size_t i = 0; i < count; ++i) raw[i] = ram_.read<std::uint16_t>(address(image_, batch.pixel[i]));
        if (image_.format != TexelFormat::rgba) {
            split(8, 8, 8);
            return;
        }
        for (std::size_t i = 0; i < count; ++i) raw[i] = ((raw[i] & 0xF800U) << 8U) | ((raw[i] & 0x07C0U) << 5U) | ((raw[i] & 0x003EU) << 2U);
        split(16, 8, 0);
    } else {
        for (std::size_t i = 0; i < count; ++i) raw[i] = ram_.read<std::uint8_t>(address(image_, batch.pixel[i]));
        split(0, 0, 0);
    }
}

void ColorImage::write(const FragmentBatch& batch, const ColorLanes& colors, const Lane<std::uint8_t>& coverage,
                       const Lane<std::uint8_t>& written) const noexcept {
    const std::size_t count = batch.count;
    Lane<std::uint32_t> value;
    const auto combine = [&](auto encode) {
        for (std::size_t i = 0; i < count; ++i) {
            value[i] = encode(static_cast<std::uint32_t>(colors[0][i]), static_cast<std::uint32_t>(colors[1][i]),
                              static_cast<std::uint32_t>(colors[2][i]), std::uint32_t{coverage[i]});
        }
    };
    const auto store = [&](auto store_at) {
        const ImageDescriptor image = image_;
        for (std::size_t i = 0; i < count; ++i) {
            if (written[i] != 0) store_at(address(image, batch.pixel[i]), i);
        }
    };
    if (image_.size == TexelSize::bits32) {
        combine([](std::uint32_t red, std::uint32_t green, std::uint32_t blue, std::uint32_t covered) {
            return (red << 24U) | (green << 16U) | (blue << 8U) | (covered << 5U);
        });
        store([&](std::uint32_t at, std::size_t i) {
            ram_.write(at, value[i]);
            ram_.write_hidden(at, (value[i] & 0x10000U) != 0 ? 3U : 0U);
            ram_.write_hidden(at + 2U, 0);
        });
    } else if (image_.size == TexelSize::bits16) {
        if (image_.format == TexelFormat::rgba) {
            combine([](std::uint32_t red, std::uint32_t green, std::uint32_t blue, std::uint32_t covered) {
                return ((red >> 3U) << 11U) | ((green >> 3U) << 6U) | ((blue >> 3U) << 1U) | (covered >> 2U);
            });
        } else {
            combine([](std::uint32_t red, std::uint32_t, std::uint32_t, std::uint32_t covered) { return (red << 8U) | (covered << 5U); });
        }
        store([&](std::uint32_t at, std::size_t i) {
            ram_.write(at, static_cast<std::uint16_t>(value[i]));
            ram_.write_hidden(at, coverage[i] & 3U);
        });
    } else {
        store([&](std::uint32_t at, std::size_t i) { ram_.write(at, static_cast<std::uint8_t>(colors[0][i])); });
    }
}

void ColorImage::fill_row(std::uint32_t pixel, std::uint32_t count, std::uint32_t color) const noexcept {
    // Le mot se répète le long de la mémoire : un point en est la part qui
    // tombe à sa place.
    const std::uint32_t per_word = image_.size == TexelSize::bits32 ? 1U : image_.size == TexelSize::bits16 ? 2U : 4U;
    const unsigned bits = 32U / per_word;
    const auto fill_one = [&] {
        write_raw(pixel, color >> (32U - bits * (1U + pixel % per_word)));
        ++pixel;
        --count;
    };
    while (count != 0 && pixel % per_word != 0) fill_one();
    const std::uint32_t words = count / per_word;
    ram_.fill(address(image_, pixel), color, words);
    pixel += words * per_word;
    count -= words * per_word;
    while (count != 0) fill_one();
}

void ColorImage::write_raw(std::uint32_t pixel, std::uint32_t value) const noexcept {
    const std::uint32_t at = address(image_, pixel);
    const auto hidden = [](std::uint32_t half) { return static_cast<std::uint8_t>((half & 1U) != 0 ? 3U : 0U); };
    if (image_.size == TexelSize::bits32) {
        ram_.write(at, value);
        ram_.write_hidden(at, hidden(value >> 16U));
        ram_.write_hidden(at + 2U, hidden(value));
    } else if (image_.size == TexelSize::bits16) {
        ram_.write(at, static_cast<std::uint16_t>(value));
        ram_.write_hidden(at, hidden(value));
    } else {
        ram_.write(at, static_cast<std::uint8_t>(value));
        if ((at & 1U) != 0) ram_.write_hidden(at, hidden(value));
    }
}

} // namespace ravenemu::n64
