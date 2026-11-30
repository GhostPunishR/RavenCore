#include "gpu/raster/rasterizer.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <utility>

namespace ravenemu::nds {

namespace {

constexpr int screen_width = 256;
constexpr int screen_height = 192;
constexpr std::int64_t unit = 1 << 16;  // t sur 16 bits de fraction

// Point du tracé : position en demi-points (x, y vers le bas), w réduit sur
// 20 bits au plus, profondeur Z, attributs (couleur, texture).
struct Point {
    std::int64_t x2{};
    std::int64_t y2{};
    std::int64_t w{};
    std::int64_t z_depth{};
    std::array<std::int64_t, 5> attributes{};
};

// Point entre a et b, à t (16 bits de fraction) : z à l'écran, w et
// attributs en perspective (a / w et 1 / w interpolés), sans inverse :
// valeur = ((1 - t) × a_a × w_b + t × a_b × w_a) / ((1 - t) × w_b + t × w_a).
Point between(const Point& a, const Point& b, std::int64_t t) noexcept {
    Point result;
    const auto weight_a = (unit - t) * b.w;
    const auto weight_b = t * a.w;
    const auto total = weight_a + weight_b;
    result.x2 = a.x2 + (b.x2 - a.x2) * t / unit;
    result.y2 = a.y2 + (b.y2 - a.y2) * t / unit;
    result.z_depth = a.z_depth + (b.z_depth - a.z_depth) * t / unit;
    if (total <= 0) {
        result.w = a.w;
        result.attributes = a.attributes;
        return result;
    }
    result.w = a.w * b.w * unit / total;
    for (std::size_t index = 0; index < result.attributes.size(); ++index)
        result.attributes[index] = (weight_a * a.attributes[index] + weight_b * b.attributes[index]) / total;
    return result;
}

// Bord gauche ou droit d'une ligne : x en 16 bits de fraction.
struct Edge {
    std::int64_t x16{};
    Point point;
};

Fragment fragment(int x, int y, const Point& point, unsigned shift, bool w_buffer) noexcept {
    Fragment result;
    result.x = x;
    result.y = y;
    const auto depth = w_buffer ? point.w << shift : point.z_depth;
    result.depth = static_cast<std::uint32_t>(std::clamp<std::int64_t>(depth, 0, 0xff'ffff));
    for (unsigned index = 0; index < 3; ++index)
        result.color[index] = static_cast<std::uint8_t>(std::clamp<std::int64_t>(point.attributes[index], 0, 63));
    result.s = static_cast<std::int32_t>(point.attributes[3]);
    result.t = static_cast<std::int32_t>(point.attributes[4]);
    return result;
}

// Polygone d'aire nulle : une ligne de sommet en sommet, un point par pas,
// extrémités comprises.
std::vector<Fragment> line(const std::vector<Point>& points, unsigned shift, bool w_buffer) {
    std::vector<Fragment> fragments;
    const auto pixel = [](const Point& point) {
        return std::pair{static_cast<int>(std::clamp<std::int64_t>(point.x2 / 2, 0, screen_width - 1)),
                         static_cast<int>(std::clamp<std::int64_t>(point.y2 / 2, 0, screen_height - 1))};
    };
    for (std::size_t index = 0; index < points.size(); ++index) {
        const auto& a = points[index];
        const auto& b = points[(index + 1) % points.size()];
        const auto [x0, y0] = pixel(a);
        const auto [x1, y1] = pixel(b);
        const auto steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
        for (int step = 0; step <= steps; ++step) {
            const auto t = steps == 0 ? 0 : std::int64_t{step} * unit / steps;
            auto result = fragment(x0 + (x1 - x0) * step / std::max(steps, 1), y0 + (y1 - y0) * step / std::max(steps, 1),
                                   between(a, b, t), shift, w_buffer);
            result.edge = true;
            const auto duplicate = std::any_of(fragments.begin(), fragments.end(),
                                               [&](const Fragment& other) { return other.x == result.x && other.y == result.y; });
            if (!duplicate) fragments.push_back(result);
        }
    }
    return fragments;
}

} // namespace

std::vector<Fragment> rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer, bool full_size) {
    std::vector<Fragment> fragments;
    if (polygon.count < 3) return fragments;
    std::int64_t max_w = 1;
    for (unsigned index = 0; index < polygon.count; ++index)
        max_w = std::max<std::int64_t>(max_w, ram.vertices[polygon.vertices[index]].clip[3]);
    const auto shift = static_cast<unsigned>(std::max(0, std::bit_width(static_cast<std::uint64_t>(max_w)) - 20));
    std::vector<Point> points;
    for (unsigned index = 0; index < polygon.count; ++index) {
        const auto& vertex = ram.vertices[polygon.vertices[index]];
        Point point;
        point.x2 = std::int64_t{vertex.screen_x} * 2;
        point.y2 = (screen_height - std::int64_t{vertex.screen_y}) * 2;
        point.w = std::max<std::int64_t>(1, std::int64_t{vertex.clip[3]} >> shift);
        const std::int64_t w = std::max<std::int32_t>(1, vertex.clip[3]);
        point.z_depth = ((std::int64_t{vertex.clip[2]} << 23) / w) + 0x80'0000;
        point.attributes = {vertex.color[0], vertex.color[1], vertex.color[2], vertex.s, vertex.t};
        points.push_back(point);
    }
    std::int64_t area = 0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const auto& a = points[index];
        const auto& b = points[(index + 1) % points.size()];
        area += a.x2 * b.y2 - b.x2 * a.y2;
    }
    if (area == 0) return line(points, shift, w_buffer);
    const auto [low, high] = std::minmax_element(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.y2 < b.y2; });
    const auto top = static_cast<int>(std::max<std::int64_t>(0, low->y2 / 2));
    const auto bottom = static_cast<int>(std::min<std::int64_t>(screen_height - 1, high->y2 / 2));
    std::vector<int> rows;
    for (int row = top; row <= bottom; ++row) {
        const auto center = std::int64_t{row} * 2 + 1;
        std::vector<Edge> crossings;
        for (unsigned index = 0; index < polygon.count; ++index) {
            const auto& a = points[index];
            const auto& b = points[(index + 1) % polygon.count];
            if (std::min(a.y2, b.y2) > center || std::max(a.y2, b.y2) <= center || a.y2 == b.y2) continue;
            const auto t = (center - a.y2) * unit / (b.y2 - a.y2);
            const auto point = between(a, b, t);
            crossings.push_back({(a.x2 << 15) + (b.x2 - a.x2) * 32768 * (center - a.y2) / (b.y2 - a.y2), point});
        }
        if (crossings.size() < 2) continue;
        const auto [left, right] =
            std::minmax_element(crossings.begin(), crossings.end(), [](const Edge& a, const Edge& b) { return a.x16 < b.x16; });
        // Petite taille : les centres compris ; pleine taille : les points que touche [gauche, droite[.
        const auto margin = full_size ? 0 : 32768;
        const auto first = static_cast<int>(full_size ? left->x16 >> 16 : (left->x16 - margin + 65535) >> 16);
        const auto last = static_cast<int>((right->x16 - margin + 65535) >> 16) - 1;
        if (last < first) continue;
        rows.push_back(row);
        for (int x = std::max(first, 0); x <= std::min(last, screen_width - 1); ++x) {
            const auto span = right->x16 - left->x16;
            const auto offset = std::clamp<std::int64_t>((std::int64_t{x} << 16) + 32768 - left->x16, 0, std::max<std::int64_t>(span, 0));
            const auto t = span > 0 ? offset * unit / span : 0;
            auto result = fragment(x, row, between(left->point, right->point, t), shift, w_buffer);
            result.edge = x == first || x == last;
            fragments.push_back(result);
        }
    }
    if (fragments.empty()) {  // aucun centre couvert : un point, aux attributs du premier sommet
        const auto& first = points.front();
        const auto x = static_cast<int>(std::clamp<std::int64_t>(first.x2 / 2, 0, screen_width - 1));
        const auto y = static_cast<int>(std::clamp<std::int64_t>(first.y2 / 2, 0, screen_height - 1));
        auto result = fragment(x, y, first, shift, w_buffer);
        result.edge = true;
        fragments.push_back(result);
        return fragments;
    }
    for (auto& fragment : fragments)
        if (fragment.y == rows.front() || fragment.y == rows.back()) fragment.edge = true;
    return fragments;
}

} // namespace ravenemu::nds
