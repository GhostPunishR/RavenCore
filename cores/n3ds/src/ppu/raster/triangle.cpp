#include "ppu/raster/triangle.hpp"

#include <algorithm>
#include <limits>

namespace ravenemu::n3ds {

namespace {

// Premier pixel dont le centre n'est pas avant cette position.
[[nodiscard]] constexpr std::int64_t first_center(std::int64_t position) noexcept {
    return ceiling_division(position - pixel_size / 2, pixel_size);
}

} // namespace

Triangle::Triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) noexcept : x_(a.x), y_(a.y) {
    const std::array vertices{&a, &b, &c};
    for (std::size_t number = 0; number < 3; ++number) {
        const auto& from = *vertices[number];
        const auto& to = *vertices[(number + 1U) % 3U];
        const auto x = to.x - from.x;
        const auto y = to.y - from.y;
        // Un centre posé juste sur un côté n'appartient qu'au triangle dont c'est le
        // côté gauche ou le haut : deux triangles voisins ne le dessinent qu'une fois.
        const bool owned = y < 0 || (y == 0 && x < 0);
        edges_[number] = {-y, x, y * from.x - x * from.y - (owned ? 0 : 1)};
    }
    const auto [low, high] = std::minmax({a.y, b.y, c.y});
    first_row_ = first_center(low);
    last_row_ = first_center(high + 1);
}

Gradients::Gradients(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) noexcept : vertices_{&a, &b, &c} {
    const auto x1 = static_cast<double>(b.x - a.x), y1 = static_cast<double>(b.y - a.y);
    const auto x2 = static_cast<double>(c.x - a.x), y2 = static_cast<double>(c.y - a.y);
    const auto scale = static_cast<double>(pixel_size) / (x1 * y2 - x2 * y1);
    slopes_ = {y2 * scale, -y1 * scale, -x2 * scale, x1 * scale};
}

std::pair<std::int64_t, std::int64_t> Triangle::columns(std::int64_t row) const noexcept {
    const auto y = row * pixel_size + pixel_size / 2;
    auto first = std::numeric_limits<std::int64_t>::min();
    auto last = std::numeric_limits<std::int64_t>::max();
    for (const auto& edge : edges_) {
        const auto rest = edge.up * y + edge.origin;
        // across × x + rest ≥ 0, x étant le centre d'un pixel
        if (edge.across > 0) first = std::max(first, first_center(ceiling_division(-rest, edge.across)));
        else if (edge.across < 0) last = std::min(last, first_center(floor_division(rest, -edge.across) + 1));
        else if (rest < 0) return {0, 0};
    }
    return {first, last};
}

} // namespace ravenemu::n3ds
