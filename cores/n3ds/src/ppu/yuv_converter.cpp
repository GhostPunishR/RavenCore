#include "ppu/yuv_converter.hpp"

#include "ppu/pixel_format.hpp"
#include "ppu/tiling.hpp"

#include <algorithm>
#include <span>
#include <vector>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t band_lines = 8;

constexpr std::int32_t rounded(double value) noexcept { return static_cast<std::int32_t>(value < 0 ? value - 0.5 : value + 0.5); }

// Les facteurs d'une norme se déduisent du poids du rouge et du bleu dans sa
// luminance. Les décalages retirent le milieu des chrominances et, pour l'étendue
// réduite, le noir à 16.
constexpr YuvCoefficients standard(double red, double blue, bool reduced) noexcept {
    const double green = 1 - red - blue;
    const double luminance = reduced ? 255.0 / 219 : 1, chrominance = reduced ? 255.0 / 224 : 1;
    const double red_v = 2 * (1 - red) * chrominance, blue_u = 2 * (1 - blue) * chrominance;
    const double green_v = red_v * red / green, green_u = blue_u * blue / green;
    const double black = reduced ? 16 * luminance : 0;
    const auto factor = [](double value) { return static_cast<std::uint16_t>(rounded(value * 256)); };
    const auto offset = [](double value) { return static_cast<std::int16_t>(rounded(value * 32)); };
    return {factor(luminance), factor(red_v), factor(green_v), factor(green_u), factor(blue_u),
            offset(-black - 128 * red_v), offset(-black + 128 * (green_v + green_u)), offset(-black - 128 * blue_u)};
}
constexpr std::array standards{standard(0.299, 0.114, false), standard(0.2126, 0.0722, false), standard(0.299, 0.114, true),
                               standard(0.2126, 0.0722, true)};
static_assert(standards.size() == yuv_standard_count);

Color color(const YuvConversion& conversion, std::int32_t y, std::int32_t u, std::int32_t v) noexcept {
    const auto& by = conversion.coefficients;
    const auto light = by.luminance * y;
    // Le résultat est tronqué après l'ajout de trois quarts.
    const auto component = [](std::int32_t value, std::int32_t offset) {
        return static_cast<std::uint8_t>(std::clamp((value + 0xc0 + offset * 8) >> 8, 0, 255));
    };
    return {component(light + by.red_v * v, by.red_offset), component(light - by.green_u * u - by.green_v * v, by.green_offset),
            component(light + by.blue_u * u, by.blue_offset), conversion.alpha};
}

class Band {
public:
    explicit Band(const YuvConversion& conversion) : conversion_(conversion), colors_(std::size_t{conversion.width} * band_lines) {}

    [[nodiscard]] bool read(const AddressSpace& space, YuvTransfers& from, std::uint32_t lines) {
        const auto width = conversion_.width;
        if (conversion_.input == YuvFormat::packed_422) {
            packed_.resize(std::size_t{width} * lines * 2U);
            if (!from.packed.read(space, packed_)) return false;
            for (std::uint32_t point = 0; point < width * lines; ++point) {
                const auto* pair = &packed_[(point & ~1U) * 2U];
                colors_[point] = color(conversion_, pair[(point & 1U) * 2U], pair[1], pair[3]);
            }
            return true;
        }
        const bool wide = conversion_.input == YuvFormat::planar_422_wide || conversion_.input == YuvFormat::planar_420_wide;
        const bool half = conversion_.input == YuvFormat::planar_420 || conversion_.input == YuvFormat::planar_420_wide;
        const std::uint32_t step = wide ? 2 : 1;
        const auto chroma_lines = half ? (lines + 1U) / 2U : lines;
        y_.resize(std::size_t{width} * lines * step);
        u_.resize(std::size_t{width / 2U} * chroma_lines * step);
        v_.resize(u_.size());
        if (!from.y.read(space, y_) || !from.u.read(space, u_) || !from.v.read(space, v_)) return false;
        for (std::uint32_t line = 0; line < lines; ++line)
            for (std::uint32_t x = 0; x < width; ++x) {
                const auto chroma = ((half ? line / 2U : line) * (width / 2U) + x / 2U) * step;
                colors_[line * width + x] = color(conversion_, y_[(line * width + x) * step], u_[chroma], v_[chroma]);
            }
        return true;
    }

    template <class Format>
    [[nodiscard]] bool write(AddressSpace& space, GappedTransfer& to, std::uint32_t lines) {
        const auto width = conversion_.width;
        const bool standing = (conversion_.rotation & 1U) != 0;
        const auto columns = standing ? lines : width, rows = standing ? width : lines;
        bytes_.resize(std::size_t{width} * lines * Format::size);
        const LinearLayout linear{columns};
        const TiledLayout tiled{columns, false};
        for (std::uint32_t row = 0; row < rows; ++row)
            for (std::uint32_t column = 0; column < columns; ++column) {
                const auto place = conversion_.tiled ? tiled.index(column, row) : linear.index(column, row);
                Format::write(&bytes_[std::size_t{place} * Format::size], colors_[turned(column, row, lines)]);
            }
        return to.write(space, bytes_);
    }

private:
    // Rang, dans la bande lue, du point que la rotation amène ici.
    [[nodiscard]] std::uint32_t turned(std::uint32_t column, std::uint32_t row, std::uint32_t lines) const noexcept {
        const auto width = conversion_.width;
        switch (conversion_.rotation & 3U) {
        case 1: return (lines - 1U - column) * width + row;
        case 2: return (lines - 1U - row) * width + (width - 1U - column);
        case 3: return column * width + (width - 1U - row);
        default: return row * width + column;
        }
    }

    const YuvConversion& conversion_;
    std::vector<Color> colors_;
    std::vector<std::uint8_t> y_, u_, v_, packed_, bytes_;
};

template <class Format>
bool convert(AddressSpace& space, const YuvConversion& conversion, YuvTransfers& transfers) {
    Band band{conversion};
    // Un pavé a huit lignes : une bande plus courte n'en remplirait aucun.
    const auto end = conversion.tiled ? conversion.lines & ~(band_lines - 1U) : conversion.lines;
    for (std::uint32_t line = 0; line < end; line += band_lines) {
        const auto lines = std::min(band_lines, end - line);
        if (!band.read(space, transfers, lines) || !band.write<Format>(space, transfers.output, lines)) return false;
    }
    return true;
}

} // namespace

const YuvCoefficients& yuv_standard(std::uint32_t number) noexcept { return standards[number % yuv_standard_count]; }

bool convert_yuv(AddressSpace& space, const YuvConversion& conversion, YuvTransfers& transfers) {
    switch (conversion.output) {
    case 0: return convert<pixel::Rgba8>(space, conversion, transfers);
    case 1: return convert<pixel::Rgb8>(space, conversion, transfers);
    case 2: return convert<pixel::Rgb5a1>(space, conversion, transfers);
    default: return convert<pixel::Rgb565>(space, conversion, transfers);
    }
}

} // namespace ravenemu::n3ds
