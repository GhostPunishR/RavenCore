#pragma once

#include <array>
#include <cstdint>

// Une figure à tracer. Un rectangle est un triangle dont les deux bords sont
// verticaux.
namespace ravenemu::n64 {

// Une grandeur interpolée, en s15.16 : sa valeur au départ du grand bord, et
// ses variations d'un point à droite, d'une ligne le long de ce bord, et
// d'une ligne à la verticale.
struct Gradient {
    std::int32_t start = 0;
    std::int32_t across = 0;
    std::int32_t along = 0;
    std::int32_t down = 0;
};

// Un bord : son abscisse et sa variation par ligne, en s15.16.
struct Edge {
    std::int32_t x = 0;
    std::int32_t slope = 0;
};

// Le grand bord va du haut en bas ; l'autre côté est fait de deux bords, celui
// du milieu puis celui du bas. Les ordonnées sont en quarts de ligne. Le grand
// bord et celui du milieu partent du haut de la ligne où est `top`, celui du
// bas part de `middle`.
struct Primitive {
    std::int32_t top = 0;
    std::int32_t middle = 0;
    std::int32_t bottom = 0;
    Edge major;
    Edge upper;
    Edge lower;
    bool major_on_left = true;

    std::uint8_t tile = 0;
    std::uint8_t highest_level = 0; // dernier niveau de détail de la texture
    bool shaded = false;
    bool textured = false;
    bool has_depth = false;
    std::array<Gradient, 4> shade{};   // rouge, vert, bleu, alpha
    std::array<Gradient, 3> texture{}; // s, t, w
    Gradient depth;

    // Le grand bord s'écarte de la figure en descendant : dans chaque ligne,
    // son point extrême est sur la dernière sous-ligne et non la première.
    [[nodiscard]] constexpr bool major_moves_out() const noexcept { return major_on_left == (major.slope < 0); }

    // Une grandeur au point extrême du grand bord, `row` lignes sous le sommet.
    // Trois quarts de ligne plus bas, elle a avancé le long du bord ; la pente
    // verticale la ramène en haut de la ligne.
    [[nodiscard]] constexpr std::int64_t on_major_edge(const Gradient& gradient, std::int32_t row) const noexcept {
        const std::int64_t value = gradient.start + std::int64_t{gradient.along} * row;
        return major_moves_out() ? value + (((std::int64_t{gradient.along} - gradient.down) * 3) >> 2) : value;
    }
};

} // namespace ravenemu::n64
