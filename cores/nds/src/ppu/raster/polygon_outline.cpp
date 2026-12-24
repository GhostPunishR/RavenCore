#include "ppu/raster/polygon_outline.hpp"

#include "ppu/raster/exact_division.hpp"
#include "ppu/raster/render_pixel.hpp"

#include <algorithm>
#include <bit>
#include <utility>

namespace ravenemu::nds {

namespace {

constexpr double unit = 65'536.0;  // t sur 16 bits de fraction

// Bornes que le moteur de géométrie ne dépasse pas (le découpage garde x, y et
// z entre -w et w) : elles protègent les calculs d'un état instantané abîmé.
constexpr std::int32_t farthest_point = 4095;
constexpr std::int64_t farthest_depth = 1 << 28;

OutlinePoint outline_point(const geometry::Vertex& vertex, unsigned w_shift) noexcept {
    const auto w = std::max<std::int32_t>(1, vertex.clip[3]);
    const auto z = (std::int64_t{vertex.clip[2]} << 23) / w + 0x80'0000;
    OutlinePoint point;
    point.x = std::clamp(vertex.screen_x, -farthest_point, farthest_point);
    point.y = static_cast<int>(render_height) - std::clamp(vertex.screen_y, -farthest_point, farthest_point);
    point.w = std::max(1, w >> w_shift);
    point.z_depth = static_cast<double>(std::clamp(z, -farthest_depth, farthest_depth));
    point.attributes = {static_cast<double>(vertex.color[0]), static_cast<double>(vertex.color[1]),
                        static_cast<double>(vertex.color[2]), static_cast<double>(vertex.s), static_cast<double>(vertex.t)};
    return point;
}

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

PolygonOutline::PolygonOutline(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool full_size) noexcept
    : full_size_(full_size) {
    if (polygon.count < 3) return;
    count_ = polygon.count;
    std::int32_t max_w = 1;
    for (unsigned index = 0; index < count_; ++index) max_w = std::max(max_w, ram.vertices[polygon.vertices[index]].clip[3]);
    w_shift_ = static_cast<unsigned>(std::max(0, std::bit_width(static_cast<std::uint32_t>(max_w)) - 20));
    flat_ = true;
    unsigned highest = 0;
    auto low = -farthest_point;
    for (unsigned index = 0; index < count_; ++index) {
        const auto& vertex = ram.vertices[polygon.vertices[index]];
        points_[index] = outline_point(vertex, w_shift_);
        flat_ = flat_ && vertex.color == ram.vertices[polygon.vertices[0]].color;
        if (points_[index].y < points_[highest].y) highest = index;
        low = std::max(low, points_[index].y);
    }
    top_ = points_[highest].y;
    bottom_ = std::max(top_, low - 1);
    if (low == top_) return;  // horizontal : aucune chaîne
    // Sommets dans le sens inverse des aiguilles d'une montre : ils descendent
    // par la gauche.
    right_chain_ = follow_chain(0, highest, !polygon.clockwise);
    static_cast<void>(follow_chain(right_chain_, highest, polygon.clockwise));
}

// Bords d'une chaîne, du sommet du haut à la dernière ligne : un bord sert
// jusqu'à la ligne de son sommet d'arrivée, et un sommet qui n'est pas plus
// bas que la ligne en cours est passé. Rend le nombre de bords rangés.
unsigned PolygonOutline::follow_chain(unsigned stored, unsigned start, bool forward) noexcept {
    auto index = start;
    for (auto row = top_; row <= bottom_;) {
        const auto next = forward ? (index + 1 == count_ ? 0 : index + 1) : (index == 0 ? count_ - 1 : index - 1);
        const auto& a = points_[index];
        const auto& b = points_[next];
        if (b.y > row) {
            row = b.y;
            const auto first = forward ? index : next;
            edges_[stored++] = {EdgeSlope{a.x, a.y, b.x, b.y}, row, first, 0.5 / (to(first).y - from(first).y)};
        }
        index = next;
    }
    return stored;
}

const PolygonOutline::Edge& PolygonOutline::edge_at(unsigned chain, int row) const noexcept {
    while (row >= edges_[chain].end) ++chain;
    return edges_[chain];
}

Crossing PolygonOutline::cross(const Edge& edge, int row) const noexcept {
    const auto& a = from(edge.index);
    const double down = (row - a.y) * 2 + 1;
    const auto width = (to(edge.index).x - a.x) * unit;
    return {a.x * 65'536 + truncated_quotient(width * down, edge.inverse), edge.index,
            static_cast<double>(truncated_quotient(unit * down, edge.inverse)), edge.slope.wide()};
}

bool PolygonOutline::is_dot() const noexcept {
    const auto all = points();
    return std::all_of(all.begin(), all.end(), [&](const OutlinePoint& point) { return point.x == all.front().x && point.y == all.front().y; });
}

// Du plus à gauche au plus à droite du premier sommet et de ses deux voisins,
// celui de droite exclu.
RowSpan PolygonOutline::horizontal() const noexcept {
    const std::array<unsigned, 3> corners{0, 1, count_ - 1};
    const auto [left, right] = std::minmax_element(corners.begin(), corners.end(),
                                                   [&](unsigned a, unsigned b) { return points_[a].x < points_[b].x; });
    RowSpan span;
    span.left = {points_[*left].x * 65'536, *left, 0.0, false};
    span.right = {points_[*right].x * 65'536, *right, 0.0, false};
    span.first = points_[*left].x;
    span.last = std::max(span.first, points_[*right].x - 1);
    span.left_end = span.first;
    span.right_begin = span.last;
    span.segment = true;
    return span;
}

RowSpan PolygonOutline::row(int row) const noexcept {
    if (right_chain_ == 0) return horizontal();
    const auto& left = edge_at(0, row);
    const auto& right = edge_at(right_chain_, row);
    const auto left_run = left.slope.at(row);
    auto right_run = right.slope.at(row);
    RowSpan span;
    span.left = cross(left, row);
    span.right = cross(right, row);
    if (left_run.first == right_run.first && left.slope == right.slope) {  // entre les deux mêmes points
        span.first = span.right_begin = left_run.first;
        span.last = span.left_end = left_run.last;
        span.segment = true;
        return span;
    }
    if (right.slope.vertical() && !(left.slope.vertical() && left_run.first == right_run.first)) {
        --right_run.first;
        --right_run.last;
    }
    if (left_run.first > right_run.last) {  // bords croisés : chacun à la place de l'autre
        const auto fill_left = full_size_ || right.slope.leftward() || !right.slope.wide();
        const auto fill_right = full_size_ || (left.slope.wide() ? !left.slope.leftward() : right.slope.vertical());
        std::swap(span.left, span.right);
        span.first = span.left_end = right_run.last + (fill_left ? 0 : 1);
        span.last = span.right_begin = left_run.first - (fill_right ? 0 : 1);
        return span;
    }
    const auto flat_bottom = row == bottom_ && left.slope.end_x() != right.slope.end_x();
    const auto fill_left = full_size_ || flat_bottom || left.slope.leftward() || !left.slope.wide();
    const auto fill_right = full_size_ || right.slope.vertical() || (right.slope.wide() && (flat_bottom || !right.slope.leftward()));
    span.first = fill_left ? left_run.first : left_run.last + 1;
    span.last = fill_right ? right_run.last : right_run.first - 1;
    if (fill_left) span.last = std::max(span.first, span.last);
    span.left_end = left_run.last;
    span.right_begin = right_run.first;
    return span;
}

} // namespace ravenemu::nds
