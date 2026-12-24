#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/edge_slope.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Contour d'un polygone à l'écran, et les points que chaque ligne en couvre.
// Les règles de remplissage sont décrites dans rasterizer.hpp.
namespace ravenemu::nds {

// Sommet ou point d'un bord : position en points (y vers le bas), w réduit sur
// 20 bits au plus, profondeur Z, attributs (couleur, texture). Des entiers,
// gardés en flottants pour les calculs du tracé (exact_division.hpp).
struct OutlinePoint {
    int x{};
    int y{};
    double w{1.0};
    double z_depth{};
    std::array<double, 5> attributes{};
};

// Point entre a et b, à t (16 bits de fraction) : z à l'écran, w et attributs
// en perspective (a / w et 1 / w interpolés) ; la position n'est pas remplie.
[[nodiscard]] OutlinePoint between(const OutlinePoint& a, const OutlinePoint& b, double t) noexcept;

// Croisement du milieu d'une ligne avec le bord qui part du sommet `edge` : x
// en 16 bits de fraction, t sur ce bord, et s'il est plus large que haut.
struct Crossing {
    int x16{};
    unsigned edge{};
    double t{};
    bool wide{};
};

// Une ligne du polygone : ses bords gauche et droit, et les points couverts,
// de `first` à `last` (aucun si last < first). Le bord gauche va de `first` à
// `left_end`, le droit de `right_begin` à `last`. `segment` : la ligne suit un
// seul bord, du polygone ou d'un point à l'autre s'il est horizontal.
struct RowSpan {
    Crossing left;
    Crossing right;
    int first{};
    int last{-1};
    int left_end{};
    int right_begin{};
    bool segment{};
};

class PolygonOutline {
public:
    static constexpr std::size_t max_points = 10;

    // `full_size` : pleine taille (GBATEK, « Polygon Size »).
    PolygonOutline(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool full_size) noexcept;

    // Première et dernière lignes, dans l'écran ou non (aucune si bottom < top).
    [[nodiscard]] int top() const noexcept { return top_; }
    [[nodiscard]] int bottom() const noexcept { return bottom_; }
    [[nodiscard]] RowSpan row(int row) const noexcept;

    // Décalage qui a réduit w sur 20 bits.
    [[nodiscard]] unsigned w_shift() const noexcept { return w_shift_; }
    // Une seule couleur aux sommets : tous les points l'ont.
    [[nodiscard]] bool flat() const noexcept { return flat_; }
    // Tous les sommets au même point de l'écran.
    [[nodiscard]] bool is_dot() const noexcept;
    // Bord qui part du sommet `edge`.
    [[nodiscard]] const OutlinePoint& from(unsigned edge) const noexcept { return points_[edge]; }
    [[nodiscard]] const OutlinePoint& to(unsigned edge) const noexcept { return points_[edge + 1 == count_ ? 0 : edge + 1]; }
    [[nodiscard]] OutlinePoint at(const Crossing& crossing) const noexcept {
        return between(from(crossing.edge), to(crossing.edge), crossing.t);
    }

private:
    // Un bord d'une chaîne, suivi jusqu'à la ligne `end` exclue.
    struct Edge {
        EdgeSlope slope;
        int end{};
        unsigned index{};  // du sommet dont il part, dans l'ordre du polygone
        double inverse{};  // 1 / (2 × (y d'arrivée - y de départ))
    };

    [[nodiscard]] std::span<const OutlinePoint> points() const noexcept { return {points_.data(), count_}; }
    [[nodiscard]] unsigned follow_chain(unsigned stored, unsigned start, bool forward) noexcept;
    [[nodiscard]] const Edge& edge_at(unsigned chain, int row) const noexcept;
    [[nodiscard]] Crossing cross(const Edge& edge, int row) const noexcept;
    [[nodiscard]] RowSpan horizontal() const noexcept;

    std::array<OutlinePoint, max_points> points_;
    std::array<Edge, max_points> edges_;  // la chaîne gauche, puis la droite
    unsigned right_chain_{};              // indice du premier bord de la droite
    unsigned count_{};
    unsigned w_shift_{};
    int top_{};
    int bottom_{-1};
    bool full_size_{};
    bool flat_{};
};

} // namespace ravenemu::nds
