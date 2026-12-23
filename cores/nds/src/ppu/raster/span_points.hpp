#pragma once

#include "ppu/raster/polygon_outline.hpp"
#include "ppu/raster/render_pixel.hpp"

#include <array>
#include <cstdint>

// Points d'un polygone sur une ligne, un tableau par grandeur : le compilateur
// les calcule alors par paquets. La profondeur d'abord ; les couleurs et la
// texture ensuite, seulement là où le test de profondeur les réclame.
// Profondeur en Z : (z / w + 1) × 800000h, interpolée à l'écran ; en W : w, et
// couleur et texture, interpolés en perspective (par 1 / w).
namespace ravenemu::nds {

class SpanPoints {
public:
    template <typename T>
    using Row = std::array<T, render_width>;

    // Position du premier point, et nombre de points, d'indice 0 à count - 1.
    int x{};
    int y{};
    unsigned count{};

    Row<std::uint32_t> depth;  // 24 bits
    Row<std::uint8_t> edge;    // bord gauche ou droit de sa ligne, ou ligne du haut ou du bas
    Row<std::uint8_t> coverage;  // 0 à 31, seulement si demandée
    std::array<Row<std::uint8_t>, 3> color;  // 6 bits par composante
    Row<std::int32_t> s;  // texture, 4 bits de fraction
    Row<std::int32_t> t;

    // Ligne `row` d'une forme pleine, dont au moins un point est à l'écran :
    // positions, profondeurs, bords et couvertures.
    void place(const PolygonOutline& outline, const RowSpan& span, int row, bool edge_row, bool w_buffer, bool with_coverage) noexcept;
    // Un seul point, au bord de tous côtés.
    void place(const PolygonOutline& outline, const OutlineDot& dot, bool w_buffer, std::uint8_t dot_coverage) noexcept;
    // Couleurs et texture des points d'indice [begin, end[.
    void interpolate(unsigned begin, unsigned end) noexcept;

private:
    void place_depth(bool w_buffer, unsigned w_shift) noexcept;
    void cover(const PolygonOutline& outline, const RowSpan& span) noexcept;

    OutlinePoint left_;
    OutlinePoint right_;
    bool flat_{};
    // t de chaque point (0 à 65536), et inverse du diviseur commun à ses attributs.
    Row<double> position_;
    Row<double> inverse_;
};

} // namespace ravenemu::nds
