#include "ppu/raster/texture_coordinates.hpp"

#include <algorithm>

namespace ravenemu::n64 {

void project_coordinates(const Lane<std::int32_t>& s, const Lane<std::int32_t>& t, const Lane<std::int32_t>& w, bool perspective,
                         std::size_t count, TextureCoordinates& out) noexcept {
    if (!perspective) {
        for (std::size_t i = 0; i < count; ++i) {
            out.s[i] = s[i] >> 16;
            out.t[i] = t[i] >> 16;
        }
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t depth = w[i] >> 16;
        out.s[i] = divide_coordinate(s[i] >> 16, depth);
        out.t[i] = divide_coordinate(t[i] >> 16, depth);
    }
}

void wrap_axis(const TileAxis& axis, const Lane<std::int32_t>& coordinates, std::size_t count, AxisSamples& out) noexcept {
    Lane<std::int32_t> shifted;
    if (axis.shift <= 10) {
        for (std::size_t i = 0; i < count; ++i) shifted[i] = coordinates[i] >> axis.shift;
    } else {
        const unsigned left = 16U - axis.shift;
        for (std::size_t i = 0; i < count; ++i) shifted[i] = static_cast<std::int16_t>(static_cast<std::uint32_t>(coordinates[i]) << left);
    }

    const std::int32_t origin = axis.low << 3;
    const std::int32_t limit = axis.high << 3;
    // Des bornes à l'envers donnent un dernier point très loin de la texture.
    const std::int32_t last = (((axis.high >> 2) - (axis.low >> 2)) & 0x3FF) << 5;
    // Sans masque, une coordonnée est toujours bornée.
    const bool clamped = axis.clamp || axis.mask == 0;
    for (std::size_t i = 0; i < count; ++i) {
        std::int32_t relative = shifted[i] - origin;
        if (clamped) {
            relative = shifted[i] >= limit ? last : relative;
            relative = relative < 0 ? 0 : relative;
        }
        out.first[i] = relative >> 5;
        out.second[i] = (relative >> 5) + 1;
        out.fraction[i] = relative & 31;
    }
    if (axis.mask == 0) return;

    const unsigned bits = std::min<unsigned>(axis.mask, 10U);
    const std::int32_t kept = (1 << bits) - 1;
    const std::int32_t mirror = axis.mirror ? 1 : 0;
    const auto wrap = [&](Lane<std::int32_t>& values) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::int32_t reversed = -((values[i] >> bits) & mirror); // tous les bits à un dans une copie retournée
            values[i] = (values[i] ^ reversed) & kept;
        }
    };
    wrap(out.first);
    wrap(out.second);
}

} // namespace ravenemu::n64
