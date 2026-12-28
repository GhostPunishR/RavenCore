#pragma once

#include "ppu/geometry/vertex.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>

// Découpe d'un triangle par le volume visible : -w ≤ x ≤ w, -w ≤ y ≤ w et
// -w ≤ z ≤ 0, plus un plan choisi par le programme.
namespace ravenemu::n3ds {

using ClipPlane = std::array<float, 4>;

class Clipper {
public:
    static constexpr std::size_t plane_limit = 7;
    // Chaque plan ajoute au plus un sommet ; une place de plus pour la vérification.
    static constexpr std::size_t vertex_limit = 3 + plane_limit + 1;

    // Polygone convexe qui reste, ou une suite vide.
    [[nodiscard]] std::span<const Vertex> clip(const Vertex& a, const Vertex& b, const Vertex& c,
                                               const std::optional<ClipPlane>& extra);

private:
    using Polygon = std::array<Vertex, vertex_limit>;
    std::array<Polygon, 2> polygons_{};
};

} // namespace ravenemu::n3ds
