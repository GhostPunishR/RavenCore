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

class Triangle {
public:
    // Les sommets tournent dans le sens contraire des aiguilles d'une montre et leur
    // surface n'est pas nulle.
    Triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) noexcept;

    // Lignes et colonnes dont le centre des pixels est dans le triangle, bornes de fin exclues.
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> rows() const noexcept { return {first_row_, last_row_}; }
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> columns(std::int64_t row) const noexcept;

    template <class Real, class Value>
    [[nodiscard]] Plane<Real> plane(Value&& value) const noexcept {
        const auto origin = static_cast<Real>(value(vertices_[0]));
        const auto first = static_cast<Real>(value(vertices_[1])) - origin;
        const auto second = static_cast<Real>(value(vertices_[2])) - origin;
        return {origin, first * static_cast<Real>(gradients_[0]) + second * static_cast<Real>(gradients_[1]),
                first * static_cast<Real>(gradients_[2]) + second * static_cast<Real>(gradients_[3])};
    }
    // Centre d'un pixel, compté depuis le premier sommet.
    template <class Real>
    [[nodiscard]] std::pair<Real, Real> offset(std::int64_t x, std::int64_t y) const noexcept {
        constexpr auto scale = static_cast<Real>(1.0 / pixel_size);
        return {static_cast<Real>(x * pixel_size + pixel_size / 2 - vertices_[0].x) * scale,
                static_cast<Real>(y * pixel_size + pixel_size / 2 - vertices_[0].y) * scale};
    }

private:
    // Côté : positif ou nul à l'intérieur.
    struct Edge {
        std::int64_t across{}, up{}, origin{};
    };
    std::array<ScreenVertex, 3> vertices_;
    std::array<Edge, 3> edges_{};
    std::array<double, 4> gradients_{};
    std::int64_t first_row_{}, last_row_{};
};

} // namespace ravenemu::n3ds
