#include "gpu/raster/rasterizer.hpp"

#include "gpu/raster/exact_division.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <span>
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
// Même w aux deux bouts : w se simplifie, exactement (une division tronquée
// de p × w par q × w, w > 0, vaut celle de p par q).
Point between(const Point& a, const Point& b, std::int64_t t) noexcept {
    Point result;
    const auto weight_a = (unit - t) * b.w;
    const auto weight_b = t * a.w;
    const auto total = weight_a + weight_b;
    result.x2 = a.x2 + (b.x2 - a.x2) * t / unit;
    result.y2 = a.y2 + (b.y2 - a.y2) * t / unit;
    result.z_depth = a.z_depth + (b.z_depth - a.z_depth) * t / unit;
    if (a.w == b.w && a.w > 0) {
        result.w = a.w;
        for (std::size_t index = 0; index < result.attributes.size(); ++index)
            result.attributes[index] = ((unit - t) * a.attributes[index] + t * b.attributes[index]) / unit;
        return result;
    }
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

// Points d'une ligne, de a à b : between, avec les produits par w constants
// sur la ligne calculés une fois, et un seul inverse par point pour ses six
// divisions (exact_division.hpp ; les quotients restent sous 2^20). Mêmes
// résultats que between, la position mise à part, inutile ici :
// (1 - t) × w_b × a_a + t × w_a × a_b = w_b × a_a + t × (w_a × a_b - w_b × a_a).
class SpanInterpolation {
public:
    SpanInterpolation(const Point& a, const Point& b) noexcept : a_(a), b_(b), w_product_(a.w * b.w * unit) {
        for (std::size_t index = 0; index < a.attributes.size(); ++index) {
            base_[index] = b.w * a.attributes[index];
            slope_[index] = a.w * b.attributes[index] - base_[index];
        }
    }
    [[nodiscard]] Point at(std::int64_t t) const noexcept {
        Point result;
        result.z_depth = a_.z_depth + (b_.z_depth - a_.z_depth) * t / unit;
        if (a_.w == b_.w && a_.w > 0) {
            result.w = a_.w;
            for (std::size_t index = 0; index < result.attributes.size(); ++index)
                result.attributes[index] = ((unit - t) * a_.attributes[index] + t * b_.attributes[index]) / unit;
            return result;
        }
        const auto total = unit * b_.w + t * (a_.w - b_.w);
        if (total <= 0) {
            result.w = a_.w;
            result.attributes = a_.attributes;
            return result;
        }
        const auto inverse = 1.0 / static_cast<double>(total);
        result.w = divide(w_product_, total, inverse);
        for (std::size_t index = 0; index < result.attributes.size(); ++index)
            result.attributes[index] = divide(unit * base_[index] + t * slope_[index], total, inverse);
        return result;
    }

private:
    const Point& a_;
    const Point& b_;
    std::int64_t w_product_;
    std::array<std::int64_t, 5> base_{};
    std::array<std::int64_t, 5> slope_{};
};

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
std::vector<Fragment> line(std::span<const Point> points, unsigned shift, bool w_buffer) {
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
    rasterize(ram, polygon, w_buffer, full_size, fragments);
    return fragments;
}

void rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer, bool full_size,
               std::vector<Fragment>& fragments) {
    fragments.clear();
    if (polygon.count < 3) return;
    std::int64_t max_w = 1;
    for (unsigned index = 0; index < polygon.count; ++index)
        max_w = std::max<std::int64_t>(max_w, ram.vertices[polygon.vertices[index]].clip[3]);
    const auto shift = static_cast<unsigned>(std::max(0, std::bit_width(static_cast<std::uint64_t>(max_w)) - 20));
    std::array<Point, 10> points_storage;
    const std::span points{points_storage.data(), polygon.count};
    for (unsigned index = 0; index < polygon.count; ++index) {
        const auto& vertex = ram.vertices[polygon.vertices[index]];
        Point point;
        point.x2 = std::int64_t{vertex.screen_x} * 2;
        point.y2 = (screen_height - std::int64_t{vertex.screen_y}) * 2;
        point.w = std::max<std::int64_t>(1, std::int64_t{vertex.clip[3]} >> shift);
        const std::int64_t w = std::max<std::int32_t>(1, vertex.clip[3]);
        point.z_depth = ((std::int64_t{vertex.clip[2]} << 23) / w) + 0x80'0000;
        point.attributes = {vertex.color[0], vertex.color[1], vertex.color[2], vertex.s, vertex.t};
        points[index] = point;
    }
    std::int64_t area = 0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const auto& a = points[index];
        const auto& b = points[(index + 1) % points.size()];
        area += a.x2 * b.y2 - b.x2 * a.y2;
    }
    if (area == 0) {
        fragments = line(points, shift, w_buffer);
        return;
    }
    const auto [low, high] = std::minmax_element(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.y2 < b.y2; });
    const auto top = static_cast<int>(std::max<std::int64_t>(0, low->y2 / 2));
    const auto bottom = static_cast<int>(std::min<std::int64_t>(screen_height - 1, high->y2 / 2));
    int first_row = -1, last_row = -1;
    std::array<Edge, 10> crossings_storage;
    for (int row = top; row <= bottom; ++row) {
        const auto center = std::int64_t{row} * 2 + 1;
        std::size_t crossing_count = 0;
        for (unsigned index = 0; index < polygon.count; ++index) {
            const auto& a = points[index];
            const auto& b = points[(index + 1) % polygon.count];
            if (std::min(a.y2, b.y2) > center || std::max(a.y2, b.y2) <= center || a.y2 == b.y2) continue;
            const auto t = (center - a.y2) * unit / (b.y2 - a.y2);
            const auto point = between(a, b, t);
            crossings_storage[crossing_count++] = {(a.x2 << 15) + (b.x2 - a.x2) * 32768 * (center - a.y2) / (b.y2 - a.y2), point};
        }
        if (crossing_count < 2) continue;
        const std::span crossings{crossings_storage.data(), crossing_count};
        const auto [left, right] =
            std::minmax_element(crossings.begin(), crossings.end(), [](const Edge& a, const Edge& b) { return a.x16 < b.x16; });
        // Petite taille : les centres compris ; pleine taille : les points que touche [gauche, droite[.
        const auto margin = full_size ? 0 : 32768;
        const auto first = static_cast<int>(full_size ? left->x16 >> 16 : (left->x16 - margin + 65535) >> 16);
        const auto last = static_cast<int>((right->x16 - margin + 65535) >> 16) - 1;
        if (last < first) continue;
        if (first_row < 0) first_row = row;
        last_row = row;
        const SpanInterpolation interpolation{left->point, right->point};
        const auto span = right->x16 - left->x16;
        const auto span_inverse = span > 0 ? 1.0 / static_cast<double>(span) : 0.0;
        for (int x = std::max(first, 0); x <= std::min(last, screen_width - 1); ++x) {
            const auto offset = std::clamp<std::int64_t>((std::int64_t{x} << 16) + 32768 - left->x16, 0, std::max<std::int64_t>(span, 0));
            const auto t = span > 0 ? divide(offset * unit, span, span_inverse) : 0;
            auto result = fragment(x, row, interpolation.at(t), shift, w_buffer);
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
        return;
    }
    for (auto& fragment : fragments)
        if (fragment.y == first_row || fragment.y == last_row) fragment.edge = true;
}

} // namespace ravenemu::nds
