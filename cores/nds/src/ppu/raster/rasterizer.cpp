#include "ppu/raster/rasterizer.hpp"

#include "ppu/raster/exact_division.hpp"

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

// Croisement d'une ligne de balayage avec le bord qui part du sommet `edge` :
// x en 16 bits de fraction, et t sur ce bord.
struct Crossing {
    std::int64_t x16{};
    unsigned edge{};
    std::int64_t t{};
};

// Une ligne du polygone : ses bords gauche et droit, et les points couverts,
// de `first` à `last` (aucun si last < first).
struct RowSpan {
    Crossing left;
    Crossing right;
    int first{};
    int last{-1};
};

// Petite taille : les centres compris ; pleine taille : les points que touche
// [gauche, droite[.
RowSpan row_span(std::span<const Point> points, int row, bool full_size) noexcept {
    const auto center = std::int64_t{row} * 2 + 1;
    std::array<Crossing, 10> crossings;
    std::size_t count = 0;
    for (unsigned index = 0; index < points.size(); ++index) {
        const auto& a = points[index];
        const auto& b = points[(index + 1) % points.size()];
        if (std::min(a.y2, b.y2) > center || std::max(a.y2, b.y2) <= center || a.y2 == b.y2) continue;
        crossings[count++] = {(a.x2 << 15) + (b.x2 - a.x2) * 32768 * (center - a.y2) / (b.y2 - a.y2), index,
                              (center - a.y2) * unit / (b.y2 - a.y2)};
    }
    RowSpan span;
    if (count < 2) return span;
    const auto [left, right] = std::minmax_element(crossings.begin(), crossings.begin() + static_cast<std::ptrdiff_t>(count),
                                                   [](const Crossing& a, const Crossing& b) { return a.x16 < b.x16; });
    const auto margin = full_size ? 0 : 32768;
    span.left = *left;
    span.right = *right;
    span.first = static_cast<int>(full_size ? left->x16 >> 16 : (left->x16 - margin + 65535) >> 16);
    span.last = static_cast<int>((right->x16 - margin + 65535) >> 16) - 1;
    return span;
}

// Couverture (0 à 31) des points d'une ligne (anti_aliasing.hpp) : partielle
// seulement au point où un bord croise le milieu de la ligne, s'il n'y passe
// pas juste entre deux points, car le polygone voisin de l'autre côté du bord
// le trace aussi, en pleine taille ; ailleurs, pleine. Par bord,
// 31 × (1/2 + h × |dy| / (|dx| + |dy|)), h étant la distance du centre du
// point au bord, sur la ligne, vers l'intérieur ; les deux voisins se
// partagent ainsi le point. Par les deux bords, la somme moins 31.
class RowCoverage {
public:
    RowCoverage(std::span<const Point> points, const RowSpan& span) noexcept
        : left_(side(points, span.left)), right_(side(points, span.right)), left_x_(span.left.x16), right_x_(span.right.x16) {}
    [[nodiscard]] std::uint8_t at(int x) const noexcept {
        const auto center = (std::int64_t{x} << 16) + 32768;
        const auto left = crosses(left_x_, x) ? by(left_, center - left_x_) : full_coverage;
        const auto right = crosses(right_x_, x) ? by(right_, right_x_ - center) : full_coverage;
        return static_cast<std::uint8_t>(std::max<std::int64_t>(0, left + right - full_coverage));
    }

private:
    struct Side {
        std::int64_t dx;
        std::int64_t dy;  // non nul : le bord croise la ligne
    };
    static Side side(std::span<const Point> points, const Crossing& crossing) noexcept {
        const auto& a = points[crossing.edge];
        const auto& b = points[(crossing.edge + 1) % points.size()];
        return {std::abs(b.x2 - a.x2), std::abs(b.y2 - a.y2)};
    }
    // Le bord croise le milieu de la ligne dans le point x, pas sur sa limite.
    static bool crosses(std::int64_t x16, int x) noexcept { return (x16 & 0xffff) != 0 && (x16 >> 16) == x; }
    // `inside` : distance au bord, en 16 bits de fraction (moins d'un demi-point).
    static std::int64_t by(const Side& side, std::int64_t inside) noexcept {
        const auto half = 32768 * (side.dx + side.dy);
        return std::clamp<std::int64_t>((full_coverage * (half + inside * side.dy) + half) / (2 * half), 0, full_coverage);
    }

    Side left_;
    Side right_;
    std::int64_t left_x_;
    std::int64_t right_x_;
};

constexpr bool covered(const RowSpan& span) noexcept { return span.first <= span.last; }
// Au moins un point de la ligne à l'écran.
constexpr bool on_screen(const RowSpan& span) noexcept { return std::max(span.first, 0) <= std::min(span.last, screen_width - 1); }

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
// extrémités comprises ; couverture nulle pour un polygone d'un point.
std::vector<Fragment> line(std::span<const Point> points, unsigned shift, bool w_buffer, bool with_coverage) {
    std::vector<Fragment> fragments;
    const auto dot = std::all_of(points.begin(), points.end(),
                                 [&](const Point& point) { return point.x2 == points.front().x2 && point.y2 == points.front().y2; });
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
            result.coverage = with_coverage && dot ? 0 : full_coverage;
            const auto duplicate = std::any_of(fragments.begin(), fragments.end(),
                                               [&](const Fragment& other) { return other.x == result.x && other.y == result.y; });
            if (!duplicate) fragments.push_back(result);
        }
    }
    return fragments;
}

} // namespace

std::vector<Fragment> rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer, bool full_size,
                                bool with_coverage) {
    std::vector<Fragment> fragments;
    rasterize(ram, polygon, w_buffer, full_size, fragments, 0, screen_height, with_coverage);
    return fragments;
}

void rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer, bool full_size,
               std::vector<Fragment>& fragments, int row_begin, int row_end, bool with_coverage) {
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
        for (const auto& point : line(points, shift, w_buffer, with_coverage))
            if (point.y >= row_begin && point.y < row_end) fragments.push_back(point);
        return;
    }
    const auto [low, high] = std::minmax_element(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.y2 < b.y2; });
    const auto top = static_cast<int>(std::max<std::int64_t>(0, low->y2 / 2));
    const auto bottom = static_cast<int>(std::min<std::int64_t>(screen_height - 1, high->y2 / 2));
    // Lignes du haut et du bas, des bords pour les contours, et un point au
    // moins à l'écran, sur tout le polygone : une bande en reçoit les mêmes
    // fragments que le polygone tracé d'un bloc.
    auto first_row = top;
    while (first_row <= bottom && !covered(row_span(points, first_row, full_size))) ++first_row;
    auto visible = first_row;
    while (visible <= bottom && !on_screen(row_span(points, visible, full_size))) ++visible;
    if (visible > bottom) {  // aucun centre couvert : un point, aux attributs du premier sommet
        const auto& first = points.front();
        const auto x = static_cast<int>(std::clamp<std::int64_t>(first.x2 / 2, 0, screen_width - 1));
        const auto y = static_cast<int>(std::clamp<std::int64_t>(first.y2 / 2, 0, screen_height - 1));
        if (y < row_begin || y >= row_end) return;
        auto result = fragment(x, y, first, shift, w_buffer);
        result.edge = true;
        result.coverage = with_coverage ? 0 : full_coverage;  // un polygone d'un point
        fragments.push_back(result);
        return;
    }
    auto last_row = bottom;
    while (!covered(row_span(points, last_row, full_size))) --last_row;
    for (int row = std::max(top, row_begin); row <= std::min(bottom, row_end - 1); ++row) {
        const auto span = row_span(points, row, full_size);
        if (!covered(span)) continue;
        const auto point = [&](const Crossing& crossing) {
            return between(points[crossing.edge], points[(crossing.edge + 1) % points.size()], crossing.t);
        };
        const auto left = point(span.left);
        const auto right = point(span.right);
        const SpanInterpolation interpolation{left, right};
        const auto width = span.right.x16 - span.left.x16;
        const auto width_inverse = width > 0 ? 1.0 / static_cast<double>(width) : 0.0;
        const auto edge_row = row == first_row || row == last_row;
        const RowCoverage coverage{points, span};
        for (int x = std::max(span.first, 0); x <= std::min(span.last, screen_width - 1); ++x) {
            const auto offset = std::clamp<std::int64_t>((std::int64_t{x} << 16) + 32768 - span.left.x16, 0, std::max<std::int64_t>(width, 0));
            const auto t = width > 0 ? divide(offset * unit, width, width_inverse) : 0;
            auto result = fragment(x, row, interpolation.at(t), shift, w_buffer);
            result.edge = edge_row || x == span.first || x == span.last;
            if (with_coverage) result.coverage = coverage.at(x);
            fragments.push_back(result);
        }
    }
}

} // namespace ravenemu::nds
