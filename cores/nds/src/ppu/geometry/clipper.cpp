#include "ppu/geometry/clipper.hpp"

namespace ravenemu::nds::geometry {

namespace {

// Distance signée à une face, positive à l'intérieur : w ∓ coordonnée.
struct Plane {
    unsigned axis;
    bool positive;  // vrai : coordonnée ≤ w ; faux : coordonnée ≥ -w
    [[nodiscard]] std::int64_t distance(const ClipVertex& vertex) const noexcept {
        const auto value = vertex.position[axis];
        return positive ? vertex.position[3] - value : vertex.position[3] + value;
    }
};

constexpr std::array<Plane, 6> planes{{{2, true}, {2, false}, {0, true}, {0, false}, {1, true}, {1, false}}};

std::int64_t lerp(std::int64_t from, std::int64_t to, std::int64_t numerator, std::int64_t denominator) noexcept {
    return from + (to - from) * numerator / denominator;
}

ClipVertex intersection(const ClipVertex& inside, const ClipVertex& outside, std::int64_t d_in, std::int64_t d_out) noexcept {
    const auto denominator = d_in - d_out;
    ClipVertex result;
    for (unsigned index = 0; index < 4; ++index)
        result.position[index] = lerp(inside.position[index], outside.position[index], d_in, denominator);
    for (unsigned index = 0; index < 3; ++index) result.color[index] = lerp(inside.color[index], outside.color[index], d_in, denominator);
    for (unsigned index = 0; index < 2; ++index)
        result.texture[index] = lerp(inside.texture[index], outside.texture[index], d_in, denominator);
    return result;
}

} // namespace

ClipResult clip_polygon(const std::vector<ClipVertex>& polygon) {
    ClipResult result;
    result.vertices = polygon;
    for (const auto& vertex : polygon)
        if (vertex.position[2] > vertex.position[3]) result.crosses_far = true;
    for (const auto& plane : planes) {
        if (result.vertices.empty()) break;
        std::vector<ClipVertex> kept;
        const auto& input = result.vertices;
        for (std::size_t index = 0; index < input.size(); ++index) {
            const auto& current = input[index];
            const auto& next = input[(index + 1) % input.size()];
            const auto d_current = plane.distance(current);
            const auto d_next = plane.distance(next);
            if (d_current >= 0) kept.push_back(current);
            else result.clipped = true;
            if ((d_current >= 0) != (d_next >= 0)) {
                if (d_current >= 0) kept.push_back(intersection(current, next, d_current, d_next));
                else kept.push_back(intersection(next, current, d_next, d_current));
            }
        }
        result.vertices = std::move(kept);
    }
    return result;
}

} // namespace ravenemu::nds::geometry
