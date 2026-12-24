#include "ppu/raster/polygon_outline.hpp"

#include "ppu/raster/edge_slope.hpp"
#include "ppu/raster/exact_division.hpp"
#include "ppu/raster/render_pixel.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>

namespace ravenemu::nds {

namespace {

constexpr double unit = 65'536.0;  // t sur 16 bits de fraction
constexpr int screen_width = static_cast<int>(render_width);
constexpr int screen_height = static_cast<int>(render_height);

// Bornes que le moteur de géométrie ne dépasse pas (le découpage garde x, y et
// z entre -w et w) : elles protègent les calculs d'un état instantané abîmé.
constexpr std::int32_t farthest_point = 4095;
constexpr std::int64_t farthest_depth = 1 << 28;

OutlinePoint outline_point(const geometry::Vertex& vertex, unsigned w_shift) noexcept {
    const auto w = std::max<std::int32_t>(1, vertex.clip[3]);
    const auto z = (std::int64_t{vertex.clip[2]} << 23) / w + 0x80'0000;
    OutlinePoint point;
    point.x2 = std::clamp(vertex.screen_x, -farthest_point, farthest_point) * 2;
    point.y2 = (screen_height - std::clamp(vertex.screen_y, -farthest_point, farthest_point)) * 2;
    point.w = std::max(1, w >> w_shift);
    point.z_depth = static_cast<double>(std::clamp(z, -farthest_depth, farthest_depth));
    point.attributes = {static_cast<double>(vertex.color[0]), static_cast<double>(vertex.color[1]),
                        static_cast<double>(vertex.color[2]), static_cast<double>(vertex.s), static_cast<double>(vertex.t)};
    return point;
}

constexpr bool covered(const RowSpan& span) noexcept { return span.first <= span.last; }
// Au moins un point de la ligne à l'écran.
constexpr bool on_screen(const RowSpan& span) noexcept { return std::max(span.first, 0) <= std::min(span.last, screen_width - 1); }

EdgeSlope edge_slope(const OutlinePoint& a, const OutlinePoint& b) noexcept { return {a.x2 / 2, a.y2 / 2, b.x2 / 2, b.y2 / 2}; }

} // namespace

// Sans inverse de w : valeur = ((1 - t) × a_a × w_b + t × a_b × w_a)
// / ((1 - t) × w_b + t × w_a). Même w aux deux bouts : w se simplifie,
// exactement (une division tronquée de p × w par q × w vaut celle de p par q).
OutlinePoint between(const OutlinePoint& a, const OutlinePoint& b, double t) noexcept {
    OutlinePoint result;
    result.z_depth = a.z_depth + static_cast<std::int32_t>((b.z_depth - a.z_depth) * t / unit);
    const auto same_w = a.w == b.w;
    const auto weight_a = (unit - t) * (same_w ? 1.0 : b.w);
    const auto weight_b = t * (same_w ? 1.0 : a.w);
    const auto total = weight_a + weight_b;
    const auto inverse = 1.0 / total;
    result.w = same_w ? a.w : large_quotient(a.w * b.w, total, inverse);
    for (std::size_t index = 0; index < result.attributes.size(); ++index)
        result.attributes[index] = truncated_quotient(weight_a * a.attributes[index] + weight_b * b.attributes[index], inverse);
    return result;
}

PolygonOutline::PolygonOutline(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool full_size) noexcept {
    if (polygon.count < 3) return;
    count_ = polygon.count;
    std::int32_t max_w = 1;
    for (unsigned index = 0; index < count_; ++index) max_w = std::max(max_w, ram.vertices[polygon.vertices[index]].clip[3]);
    w_shift_ = static_cast<unsigned>(std::max(0, std::bit_width(static_cast<std::uint32_t>(max_w)) - 20));
    flat_ = true;
    auto low = farthest_point * 4;
    auto high = -farthest_point * 4;
    for (unsigned index = 0; index < count_; ++index) {
        const auto& vertex = ram.vertices[polygon.vertices[index]];
        points_[index] = outline_point(vertex, w_shift_);
        flat_ = flat_ && vertex.color == ram.vertices[polygon.vertices[0]].color;
        low = std::min(low, points_[index].y2);
        high = std::max(high, points_[index].y2);
    }
    if (aligned()) {
        if (drawn_as_line(full_size)) shape_ = Shape::line;
        return;
    }
    shape_ = Shape::area;
    const auto wireframe = ((polygon.attributes >> 16U) & 31U) == 0;  // alpha 0
    extent_ = wireframe ? Extent::wireframe : full_size ? Extent::full : Extent::small;
    top_ = std::max(0, low / 2);
    bottom_ = std::min(screen_height - 1, high / 2);
    for (unsigned index = 0; index < count_; ++index) {
        const auto& a = from(index);
        const auto& b = to(index);
        if (a.y2 == b.y2) continue;  // horizontal : [low, high[ reste vide
        edges_[index] = {std::min(a.y2, b.y2), std::max(a.y2, b.y2), a.x2 * 32'768, a.y2, (b.x2 - a.x2) * 32'768.0,
                         1.0 / (b.y2 - a.y2)};
    }
}

// Tous les sommets sur une même droite. Un quadrilatère replié sur lui-même,
// d'aire signée nulle aussi, n'en est pas : la console le remplit.
bool PolygonOutline::aligned() const noexcept {
    const auto all = points();
    const auto& a = all.front();
    const auto other = std::find_if(all.begin(), all.end(), [&](const OutlinePoint& point) { return point.x2 != a.x2 || point.y2 != a.y2; });
    return other == all.end() || std::all_of(other, all.end(), [&](const OutlinePoint& point) {
               return std::int64_t{other->x2 - a.x2} * (point.y2 - a.y2) == std::int64_t{point.x2 - a.x2} * (other->y2 - a.y2);
           });
}

// Des sommets alignés donnent une ligne si deux sommets de suite sont
// confondus : c'est un segment, toujours dessiné (GBATEK). Sinon, le polygone
// est vu par la tranche : comme tout polygone, il perd son bord droit en petite
// taille, et même en pleine taille si ce bord est vertical ; il n'en reste rien.
bool PolygonOutline::drawn_as_line(bool full_size) const noexcept {
    auto vertical = true;
    for (unsigned index = 0; index < count_; ++index) {
        const auto& a = from(index);
        const auto& b = to(index);
        if (a.x2 == b.x2 && a.y2 == b.y2) return true;
        vertical = vertical && a.x2 == points_[0].x2;
    }
    return full_size && !vertical;
}

bool PolygonOutline::is_dot() const noexcept {
    const auto all = points();
    return std::all_of(all.begin(), all.end(), [&](const OutlinePoint& point) { return point.x2 == all.front().x2 && point.y2 == all.front().y2; });
}

// Fil de fer : les bords gauche et droit suivent leur pente (edge_slope.hpp),
// d'un seul tenant même en pente douce ; un bord droit vertical garde le point
// d'avant (GBATEK, « Polygon Size »).
void PolygonOutline::follow_slopes(int row, RowSpan& span) const noexcept {
    const auto run = [&](const Crossing& crossing, int vertical) {
        const auto& a = from(crossing.edge);
        const auto& b = to(crossing.edge);
        return a.x2 == b.x2 ? EdgeRun{vertical, vertical} : edge_slope(a, b).at(row);
    };
    const auto left = run(span.left, span.first);
    const auto right = run(span.right, span.last);
    span.first = std::min(left.first, right.first);
    span.last = std::max(left.last, right.last);
    span.left_end = left.last;
    span.right_begin = right.first;
}

// Petite taille : les centres compris ; pleine taille : les points que touche
// [gauche, droite[ ; fil de fer : follow_slopes.
RowSpan PolygonOutline::row(int row) const noexcept {
    const auto center = row * 2 + 1;
    RowSpan span;
    unsigned crossings = 0;
    for (unsigned index = 0; index < count_; ++index) {
        const auto& edge = edges_[index];
        if (center < edge.low || center >= edge.high) continue;
        const double down = center - edge.origin_y2;
        const Crossing crossing{edge.origin_x16 + truncated_quotient(edge.slope * down, edge.inverse), index,
                                static_cast<double>(truncated_quotient(unit * down, edge.inverse))};
        if (crossings == 0 || crossing.x16 < span.left.x16) span.left = crossing;
        if (crossings == 0 || crossing.x16 >= span.right.x16) span.right = crossing;
        ++crossings;
    }
    if (crossings < 2) return {};
    const auto small = extent_ == Extent::small;
    const auto margin = small ? 32'768 : 0;
    span.first = (small ? span.left.x16 - margin + 65'535 : span.left.x16) >> 16;
    span.last = ((span.right.x16 - margin + 65'535) >> 16) - 1;
    span.left_end = span.first;
    span.right_begin = span.last;
    if (extent_ == Extent::wireframe) follow_slopes(row, span);
    return span;
}

OutlineRows PolygonOutline::rows() const noexcept {
    OutlineRows rows{top_, bottom_, false};
    while (rows.first <= bottom_ && !covered(row(rows.first))) ++rows.first;
    for (auto seen = rows.first; seen <= bottom_ && !rows.visible; ++seen) rows.visible = on_screen(row(seen));
    if (!rows.visible) return rows;
    while (!covered(row(rows.last))) --rows.last;
    return rows;
}

OutlineDot PolygonOutline::dot() const noexcept {
    const auto& first = points_[0];
    return {std::clamp(first.x2 / 2, 0, screen_width - 1), std::clamp(first.y2 / 2, 0, screen_height - 1), first};
}

// Une ligne de sommet en sommet, qui suit les pentes de la console
// (edge_slope.hpp) ; rien hors de l'écran. Un bord d'un point ne compte que si
// tout le polygone en est un. Les attributs sont ceux du centre du point, le
// long du plus grand côté.
std::vector<OutlineDot> PolygonOutline::line(int row_begin, int row_end) const {
    std::vector<OutlineDot> dots;
    const auto single = is_dot();
    for (unsigned index = 0; index < count_; ++index) {
        const auto& a = from(index);
        const auto& b = to(index);
        const auto dx = b.x2 - a.x2;
        const auto dy = b.y2 - a.y2;
        if (!single && dx == 0 && dy == 0) continue;
        const auto wide = std::abs(dx) >= std::abs(dy);
        const auto slope = edge_slope(a, b);
        for (int y = std::max(slope.top(), row_begin); y <= std::min(slope.bottom(), row_end - 1); ++y) {
            const auto run = slope.at(y);
            for (int x = std::max(run.first, 0); x <= std::min(run.last, screen_width - 1); ++x) {
                const auto drawn = std::any_of(dots.begin(), dots.end(), [&](const OutlineDot& other) { return other.x == x && other.y == y; });
                if (drawn) continue;
                const auto along = wide ? x * 2 + 1 - a.x2 : y * 2 + 1 - a.y2;
                const auto t = single ? 0 : along * 65'536 / (wide ? dx : dy);
                dots.push_back({x, y, between(a, b, t)});
            }
        }
    }
    return dots;
}

} // namespace ravenemu::nds
