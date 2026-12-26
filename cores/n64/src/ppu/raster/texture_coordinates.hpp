#pragma once

#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/tile.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

// Des coordonnées interpolées aux points d'une texture : division par la
// profondeur, puis décalage, bornes, répétition et miroir du descripteur.
namespace ravenemu::n64 {

// Coordonnées de texture en s10.5.
struct TextureCoordinates {
    Lane<std::int32_t> s, t;
};

// L'inverse d'une profondeur comme le RDP le calcule : une table de 64 points
// de 1/x entre 0,5 et 1, et une droite entre deux points.
class ReciprocalTable {
public:
    // `depth` entre 0x4000 et 0x7FFF ; rend 2^28 / depth.
    [[nodiscard]] static constexpr std::int32_t at(std::uint32_t depth) noexcept {
        const std::uint32_t index = (depth >> 8U) & 63U;
        const auto fraction = static_cast<std::int32_t>(depth & 0xFFU);
        return points[index] - (((points[index] - points[index + 1U]) * fraction) >> 8);
    }

private:
    static constexpr std::array<std::int32_t, 65> make_points() noexcept {
        std::array<std::int32_t, 65> table{};
        for (std::int32_t i = 0; i < 65; ++i) table[static_cast<std::size_t>(i)] = ((1 << 21) / (64 + i) + 1) / 2;
        return table;
    }
    static const std::array<std::int32_t, 65> points;
};

inline constexpr std::array<std::int32_t, 65> ReciprocalTable::points = ReciprocalTable::make_points();

// Une coordonnée divisée : `value` et `depth` sont les parties entières des
// valeurs interpolées. Une profondeur nulle ou négative sature.
[[nodiscard]] constexpr std::int32_t divide_coordinate(std::int32_t value, std::int32_t depth) noexcept {
    constexpr std::int32_t highest = 0x7FFF;
    constexpr std::int32_t lowest = -0x8000;
    if (depth <= 0) return value < 0 ? lowest : highest;
    const auto shift = static_cast<unsigned>(std::countl_zero(static_cast<std::uint32_t>(depth))) - 17U;
    const std::int64_t product = std::int64_t{value} * ReciprocalTable::at(static_cast<std::uint32_t>(depth) << shift);
    const std::int64_t quotient = (product * (std::int64_t{1} << shift)) >> 13;
    return quotient < lowest ? lowest : quotient > highest ? highest : static_cast<std::int32_t>(quotient);
}

// De s, t et w en s15.16 à des coordonnées en s10.5.
void project_coordinates(const Lane<std::int32_t>& s, const Lane<std::int32_t>& t, const Lane<std::int32_t>& w, bool perspective,
                         std::size_t count, TextureCoordinates& out) noexcept;

// Les deux points voisins d'une coordonnée sur un axe, et la distance au
// premier en trente-deuxièmes.
struct AxisSamples {
    Lane<std::int32_t> first, second, fraction;
};

void wrap_axis(const TileAxis& axis, const Lane<std::int32_t>& coordinates, std::size_t count, AxisSamples& out) noexcept;

} // namespace ravenemu::n64
