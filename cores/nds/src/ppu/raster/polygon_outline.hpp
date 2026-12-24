#pragma once

#include "ppu/geometry/polygon_ram.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Contour d'un polygone convexe à l'écran, et les points que chaque ligne en
// couvre. Les règles de remplissage sont décrites dans rasterizer.hpp.
namespace ravenemu::nds {

// Sommet ou point d'un bord : position en demi-points (x, y vers le bas), w
// réduit sur 20 bits au plus, profondeur Z, attributs (couleur, texture). Des
// entiers, gardés en flottants pour les calculs du tracé (exact_division.hpp).
struct OutlinePoint {
    int x2{};
    int y2{};
    double w{1.0};
    double z_depth{};
    std::array<double, 5> attributes{};
};

// Point entre a et b, à t (16 bits de fraction) : z à l'écran, w et attributs
// en perspective (a / w et 1 / w interpolés) ; la position n'est pas remplie.
[[nodiscard]] OutlinePoint between(const OutlinePoint& a, const OutlinePoint& b, double t) noexcept;

// Croisement d'une ligne de balayage avec le bord qui part du sommet `edge` :
// x en 16 bits de fraction, et t sur ce bord.
struct Crossing {
    int x16{};
    unsigned edge{};
    double t{};
};

// Une ligne du polygone : ses bords gauche et droit, et les points couverts,
// de `first` à `last` (aucun si last < first). Le bord gauche va de `first` à
// `left_end`, le droit de `right_begin` à `last`.
struct RowSpan {
    Crossing left;
    Crossing right;
    int first{};
    int last{-1};
    int left_end{};
    int right_begin{};
};

// Point isolé : d'une ligne tracée de sommet en sommet, ou d'un polygone qui
// ne couvre le centre d'aucun point.
struct OutlineDot {
    int x{};
    int y{};
    OutlinePoint point;
};

// Première et dernière lignes couvertes, des bords pour les contours, et si un
// point au moins est à l'écran : elles valent pour le polygone entier, quelle
// que soit la bande tracée.
struct OutlineRows {
    int first{};
    int last{-1};
    bool visible{};
};

class PolygonOutline {
public:
    enum class Shape : std::uint8_t { nothing, line, area };
    static constexpr std::size_t max_points = 10;

    // `full_size` : pleine taille (GBATEK, « Polygon Size »).
    PolygonOutline(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool full_size) noexcept;

    [[nodiscard]] Shape shape() const noexcept { return shape_; }
    // Décalage qui a réduit w sur 20 bits.
    [[nodiscard]] unsigned w_shift() const noexcept { return w_shift_; }
    // Une seule couleur aux sommets : tous les points l'ont.
    [[nodiscard]] bool flat() const noexcept { return flat_; }
    // Lignes de l'écran que le polygone peut couvrir.
    [[nodiscard]] int top() const noexcept { return top_; }
    [[nodiscard]] int bottom() const noexcept { return bottom_; }
    // Bord qui part du sommet `edge`.
    [[nodiscard]] const OutlinePoint& from(unsigned edge) const noexcept { return points_[edge]; }
    [[nodiscard]] const OutlinePoint& to(unsigned edge) const noexcept { return points_[edge + 1 == count_ ? 0 : edge + 1]; }
    [[nodiscard]] OutlinePoint at(const Crossing& crossing) const noexcept {
        return between(from(crossing.edge), to(crossing.edge), crossing.t);
    }

    // Forme pleine : la ligne `row`, et les lignes couvertes.
    [[nodiscard]] RowSpan row(int row) const noexcept;
    [[nodiscard]] OutlineRows rows() const noexcept;
    // Un point, au premier sommet : le polygone n'en couvre aucun.
    [[nodiscard]] OutlineDot dot() const noexcept;
    // Sommets alignés : les points de la ligne, dans [row_begin, row_end[ ;
    // `is_dot` : tous les sommets sont confondus.
    [[nodiscard]] std::vector<OutlineDot> line(int row_begin, int row_end) const;
    [[nodiscard]] bool is_dot() const noexcept;

private:
    enum class Extent : std::uint8_t { small, full, wireframe };

    // Bord qui croise les lignes dont le milieu est dans [low, high[.
    struct Edge {
        int low{};
        int high{};
        int origin_x16{};  // x et y du sommet de départ
        int origin_y2{};
        double slope{};  // dx, en 16 bits de fraction
        double inverse{};
    };

    [[nodiscard]] std::span<const OutlinePoint> points() const noexcept { return {points_.data(), count_}; }
    [[nodiscard]] bool aligned() const noexcept;
    [[nodiscard]] bool drawn_as_line(bool full_size) const noexcept;
    void follow_slopes(int row, RowSpan& span) const noexcept;

    std::array<OutlinePoint, max_points> points_;
    std::array<Edge, max_points> edges_;
    unsigned count_{};
    unsigned w_shift_{};
    int top_{};
    int bottom_{-1};
    Shape shape_{Shape::nothing};
    Extent extent_{Extent::small};
    bool flat_{};
};

} // namespace ravenemu::nds
