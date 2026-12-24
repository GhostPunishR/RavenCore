#pragma once

#include <algorithm>
#include <cstdint>

// Points de l'écran que suit un bord, ligne par ligne. GBATEK ne donne pas
// cette règle ; RavenCore la déduit des points relevés sur une console, sur les
// 198 404 segments qui partent des quatre coins de l'écran
// (docs/nds_test_roms.md) :
// - un bord va de son sommet du haut, compris, à celui du bas, exclu ; un
//   bord horizontal, de son sommet de gauche, compris, à celui de droite,
//   exclu ;
// - la pente est largeur × (1 / hauteur), l'inverse tronqué à 18 bits de
//   fraction, et la position avance d'une pente par ligne ;
// - un bord plus haut que large a un point par ligne ; un autre, avec un
//   demi-point d'avance, va jusqu'au point qui précède le début de la ligne
//   suivante, calculé sans les 9 bits bas de la position ;
// - un bord vers la gauche est le miroir du même bord vers la droite.
namespace ravenemu::nds {

// Points d'un bord sur une ligne, de `first` à `last` (aucun si last < first).
struct EdgeRun {
    int first{};
    int last{-1};
};

class EdgeSlope {
public:
    constexpr EdgeSlope() noexcept = default;
    // Les deux sommets, dans un ordre quelconque, en points, y vers le bas.
    constexpr EdgeSlope(int x0, int y0, int x1, int y1) noexcept
        : x_(y0 <= y1 ? x0 : x1),
          top_(std::min(y0, y1)),
          width_(std::max(x0, x1) - std::min(x0, x1)),
          height_(std::max(y0, y1) - top_),
          left_(std::min(x0, x1)),
          leftward_(y0 <= y1 ? x1 < x0 : x0 < x1),
          step_(height_ == 0 ? 0 : width_ * (one / height_)) {}

    [[nodiscard]] constexpr int top() const noexcept { return top_; }
    // Dernière ligne du bord.
    [[nodiscard]] constexpr int bottom() const noexcept { return top_ + std::max(height_, 1) - 1; }

    [[nodiscard]] constexpr bool vertical() const noexcept { return width_ == 0; }
    // Plus large que haut : plusieurs points par ligne.
    [[nodiscard]] constexpr bool wide() const noexcept { return width_ > height_; }
    // Descend vers la gauche.
    [[nodiscard]] constexpr bool leftward() const noexcept { return leftward_; }
    // x du sommet du bas.
    [[nodiscard]] constexpr int end_x() const noexcept { return leftward_ ? x_ - width_ : x_ + width_; }

    // Deux bords qui joignent les deux mêmes points.
    [[nodiscard]] constexpr bool operator==(const EdgeSlope&) const noexcept = default;

    [[nodiscard]] constexpr EdgeRun at(int row) const noexcept {
        if (row < top_ || row > bottom()) return {};
        if (height_ == 0) return {left_, left_ + std::max(width_, 1) - 1};
        const auto x_major = width_ >= height_;
        const auto position = (row - top_) * step_ + (x_major ? one / 2 : 0);
        const auto first = static_cast<int>(position >> fraction);
        auto last = first;
        if (x_major) {
            const auto next = static_cast<int>(((position & ~dropped) + step_) >> fraction);
            last = std::max(first, std::min(next, width_) - 1);
        }
        if (leftward_) return {x_ - 1 - last, x_ - 1 - first};
        return {x_ + first, x_ + last};
    }

private:
    static constexpr int fraction = 18;
    static constexpr std::int64_t one = 1 << fraction;
    static constexpr std::int64_t dropped = (1 << 9) - 1;

    int x_{};  // du sommet du haut
    int top_{};
    int width_{};
    int height_{};
    int left_{};
    bool leftward_{};
    std::int64_t step_{};
};

} // namespace ravenemu::nds
