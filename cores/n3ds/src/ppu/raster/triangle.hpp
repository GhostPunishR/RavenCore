#pragma once

#include "ppu/geometry/vertex.hpp"

#include <array>
#include <cstdint>
#include <utility>

// Triangle posé sur l'image : quels pixels il couvre, et la valeur de chaque
// composante en chacun d'eux.
namespace ravenemu::n3ds {

// Sommet à l'écran, au 256e de pixel, y vers le haut.
struct ScreenVertex {
    std::int64_t x{}, y{};
    float inverse_w{};
    double depth{};
    const Vertex* vertex{};
};

inline constexpr std::int64_t pixel_size = 256;

// Quotients arrondis vers le bas et vers le haut, pour un diviseur positif.
[[nodiscard]] constexpr std::int64_t floor_division(std::int64_t value, std::int64_t divisor) noexcept {
    return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}
[[nodiscard]] constexpr std::int64_t ceiling_division(std::int64_t value, std::int64_t divisor) noexcept {
    return -floor_division(-value, divisor);
}

// Valeur qui varie linéairement à l'écran, à partir du premier sommet.
template <class Real>
struct Plane {
    Real origin{}, across{}, up{};
    [[nodiscard]] Real at(Real x, Real y) const noexcept { return origin + across * x + up * y; }
};

// Les sommets d'un triangle tournent dans le sens contraire des aiguilles d'une montre
// et sa surface n'est pas nulle.
class Triangle {
public:
    Triangle() = default;
    Triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) noexcept;

    // Lignes et colonnes dont le centre des pixels est dans le triangle, bornes de fin exclues.
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> rows() const noexcept { return {first_row_, last_row_}; }
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> columns(std::int64_t row) const noexcept;

    // Centre d'un pixel, compté depuis le premier sommet.
    template <class Real>
    [[nodiscard]] std::pair<Real, Real> offset(std::int64_t x, std::int64_t y) const noexcept {
        constexpr auto scale = static_cast<Real>(1.0 / pixel_size);
        return {static_cast<Real>(x * pixel_size + pixel_size / 2 - x_) * scale, static_cast<Real>(y * pixel_size + pixel_size / 2 - y_) * scale};
    }

private:
    // Côté : positif ou nul à l'intérieur.
    struct Edge {
        std::int64_t across{}, up{}, origin{};
    };
    std::array<Edge, 3> edges_{};
    std::int64_t x_{}, y_{};  // premier sommet
    std::int64_t first_row_{}, last_row_{};
};

// Pentes d'un triangle : de la valeur de chaque sommet à celle de chaque pixel.
class Gradients {
public:
    Gradients(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) noexcept;

    template <class Real, class Value>
    [[nodiscard]] Plane<Real> plane(Value&& value) const noexcept {
        const auto origin = static_cast<Real>(value(*vertices_[0]));
        const auto first = static_cast<Real>(value(*vertices_[1])) - origin;
        const auto second = static_cast<Real>(value(*vertices_[2])) - origin;
        return {origin, first * static_cast<Real>(slopes_[0]) + second * static_cast<Real>(slopes_[1]),
                first * static_cast<Real>(slopes_[2]) + second * static_cast<Real>(slopes_[3])};
    }

private:
    std::array<const ScreenVertex*, 3> vertices_;
    std::array<double, 4> slopes_{};
};

// Triangle prêt à peindre.
struct PreparedTriangle {
    Triangle shape;
    std::int64_t begin{}, end{};  // lignes de l'image qu'il touche
    Plane<double> depth;
    Plane<float> inverse_w;
    // Composantes divisées par w ; seules celles que le tracé emploie sont calculées.
    std::array<Plane<float>, semantic::count> values{};
};

} // namespace ravenemu::n3ds
