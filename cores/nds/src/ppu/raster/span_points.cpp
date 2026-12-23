#include "ppu/raster/span_points.hpp"

#include "ppu/raster/exact_division.hpp"

#include <algorithm>
#include <cstdlib>

namespace ravenemu::nds {

namespace {

constexpr double unit = 65'536.0;  // t sur 16 bits de fraction

// Couverture (0 à 31) d'un point par un bord qui croise le milieu de la ligne
// dans ce point (anti_aliasing.hpp) : 31 × (1/2 + h × |dy| / (|dx| + |dy|)), h
// étant la distance du centre du point au bord, sur la ligne, vers l'intérieur
// (`inside`, en 16 bits de fraction) ; les deux voisins se partagent le point.
int side_coverage(const PolygonOutline& outline, unsigned edge, int inside) noexcept {
    const auto dx = std::abs(outline.to(edge).x2 - outline.from(edge).x2);
    const std::int64_t dy = std::abs(outline.to(edge).y2 - outline.from(edge).y2);
    const auto half = 32'768 * (dx + dy);
    return static_cast<int>(std::clamp<std::int64_t>((full_coverage * (half + inside * dy) + half) / (2 * half), 0, full_coverage));
}

} // namespace

void SpanPoints::place(const PolygonOutline& outline, const RowSpan& span, int row, bool edge_row, bool w_buffer,
                       bool with_coverage) noexcept {
    x = std::max(span.first, 0);
    y = row;
    count = static_cast<unsigned>(std::min(span.last, static_cast<int>(render_width) - 1) - x + 1);
    left_ = outline.at(span.left);
    right_ = outline.at(span.right);
    flat_ = outline.flat();
    const double width = span.right.x16 - span.left.x16;
    if (width > 0.0) {
        const auto inverse = 1.0 / width;
        const auto start = x * 65'536 + 32'768 - span.left.x16;
        for (unsigned index = 0; index < count; ++index) {
            const double offset = start + static_cast<int>(index) * 65'536;
            const auto after = offset < 0.0 ? 0.0 : offset;
            const auto inside = after < width ? after : width;
            position_[index] = static_cast<std::int32_t>((inside * unit + 0.5) * inverse);
        }
    } else {
        std::fill_n(position_.begin(), count, 0.0);
    }
    place_depth(w_buffer, outline.w_shift());
    std::fill_n(edge.begin(), count, static_cast<std::uint8_t>(edge_row ? 1 : 0));
    const auto left_end = std::min(span.left_end - x + 1, static_cast<int>(count));
    if (left_end > 0) std::fill_n(edge.begin(), left_end, std::uint8_t{1});
    const auto right_begin = std::max(span.right_begin - x, 0);
    if (right_begin < static_cast<int>(count)) std::fill(edge.begin() + right_begin, edge.begin() + static_cast<int>(count), std::uint8_t{1});
    if (with_coverage) cover(outline, span);
}

void SpanPoints::place(const PolygonOutline& outline, const OutlineDot& dot, bool w_buffer, std::uint8_t dot_coverage) noexcept {
    x = dot.x;
    y = dot.y;
    count = 1;
    left_ = dot.point;
    right_ = dot.point;
    flat_ = false;
    position_[0] = 0.0;
    place_depth(w_buffer, outline.w_shift());
    edge[0] = 1;
    coverage[0] = dot_coverage;
}

void SpanPoints::place_depth(bool w_buffer, unsigned w_shift) noexcept {
    constexpr std::int32_t farthest = 0xff'ffff;
    if (!w_buffer) {
        const auto base = static_cast<std::int32_t>(left_.z_depth);
        const auto slope = (right_.z_depth - left_.z_depth) / unit;
        for (unsigned index = 0; index < count; ++index) {
            const auto value = base + static_cast<std::int32_t>(slope * position_[index]);
            depth[index] = static_cast<std::uint32_t>(std::clamp(value, 0, farthest));
        }
        return;
    }
    const auto product = left_.w * right_.w;
    const auto total = unit * right_.w;
    const auto slope = left_.w - right_.w;
    for (unsigned index = 0; index < count; ++index) {
        const auto divisor = total + position_[index] * slope;
        const auto w = static_cast<std::uint32_t>(large_quotient(product, divisor, 1.0 / divisor)) << w_shift;
        depth[index] = std::min<std::uint32_t>(w, farthest);
    }
}

// Couverture partielle seulement au point où un bord croise le milieu de la
// ligne, s'il n'y passe pas juste entre deux points, car le polygone voisin de
// l'autre côté du bord le trace aussi, en pleine taille ; ailleurs, pleine. Par
// les deux bords, la somme moins 31.
void SpanPoints::cover(const PolygonOutline& outline, const RowSpan& span) noexcept {
    std::fill_n(coverage.begin(), count, full_coverage);
    const auto reduce = [&](const Crossing& crossing, int direction) {
        const auto index = (crossing.x16 >> 16) - x;
        if ((crossing.x16 & 0xffff) == 0 || index < 0 || index >= static_cast<int>(count)) return;
        const auto center = (x + index) * 65'536 + 32'768;
        auto& value = coverage[static_cast<unsigned>(index)];
        const auto side = side_coverage(outline, crossing.edge, (center - crossing.x16) * direction);
        value = static_cast<std::uint8_t>(std::max(0, value + side - full_coverage));
    };
    reduce(span.left, 1);
    reduce(span.right, -1);
}

// Mêmes valeurs que `between`, à chaque t : (1 - t) × w_b × a_a + t × w_a × a_b
// = w_b × a_a + t × (w_a × a_b - w_b × a_a). Même w aux deux bouts : il se
// simplifie.
void SpanPoints::interpolate(unsigned begin, unsigned end) noexcept {
    const auto same_w = left_.w == right_.w;
    const auto weight_a = same_w ? 1.0 : right_.w;
    const auto weight_b = same_w ? 1.0 : left_.w;
    if (same_w) {
        std::fill(inverse_.begin() + begin, inverse_.begin() + end, 1.0 / unit);
    } else {
        const auto total = unit * weight_a;
        const auto slope = weight_b - weight_a;
        for (auto index = begin; index < end; ++index) inverse_[index] = 1.0 / (total + position_[index] * slope);
    }
    const auto each = [&](std::size_t attribute, auto& row, auto convert) {
        const auto base = unit * (weight_a * left_.attributes[attribute]);
        const auto slope = weight_b * right_.attributes[attribute] - weight_a * left_.attributes[attribute];
        for (auto index = begin; index < end; ++index)
            row[index] = convert(truncated_quotient(base + position_[index] * slope, inverse_[index]));
    };
    const auto component = [](std::int32_t value) { return static_cast<std::uint8_t>(std::clamp(value, 0, 63)); };
    for (std::size_t index = 0; index < 3; ++index) {
        if (flat_) std::fill(color[index].begin() + begin, color[index].begin() + end, component(static_cast<std::int32_t>(left_.attributes[index])));
        else each(index, color[index], component);
    }
    const auto coordinate = [](std::int32_t value) { return value; };
    each(3, s, coordinate);
    each(4, t, coordinate);
}

} // namespace ravenemu::nds
