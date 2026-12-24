#include "ppu/raster/span_points.hpp"

#include "ppu/raster/exact_division.hpp"

#include <algorithm>
#include <cstdlib>

namespace ravenemu::nds {

namespace {

constexpr double unit = 65'536.0;  // t sur 16 bits de fraction

// Points dont le centre est avant `x16` (16 bits de fraction), à partir de x.
int centers_before(int x, int x16) noexcept { return ((x16 - 32'768 + 65'535) >> 16) - x; }

} // namespace

// Entre les deux croisements, les attributs vont d'un bord à l'autre. Un bord
// en pente douce compte aussi des points au-delà de son croisement : ils ont
// les attributs du bord, au centre de leur colonne. Les autres points au-delà,
// au plus un par bord, ont ceux du croisement.
void SpanPoints::place(const PolygonOutline& outline, const RowSpan& span, int row, bool w_buffer, bool with_coverage) noexcept {
    x = std::max(span.first, 0);
    y = row;
    count = static_cast<unsigned>(std::min(span.last, static_cast<int>(render_width) - 1) - x + 1);
    flat_ = outline.flat();
    stretch_count_ = 0;
    const auto inside = [&](int index) { return static_cast<unsigned>(std::clamp(index, 0, static_cast<int>(count))); };
    const auto begin = span.left.wide ? inside(centers_before(x, span.left.x16)) : 0U;
    const auto end = span.right.wide ? std::max(begin, inside(centers_before(x, span.right.x16 + 1))) : count;
    const auto along = [&](unsigned first, unsigned last, unsigned start) {
        const auto &a = outline.from(start), &b = outline.to(start);
        auto& points = add_stretch(first, last, a.x * 65'536, b.x * 65'536);
        points.from = a;
        points.to = b;
    };
    if (begin > 0) along(0, begin, span.left.edge);
    if (begin < end) {
        auto& points = add_stretch(begin, end, span.left.x16, span.right.x16);
        points.from = outline.at(span.left);
        points.to = outline.at(span.right);
    }
    if (end < count) along(end, count, span.right.edge);
    for (unsigned index = 0; index < stretch_count_; ++index) place_depth(stretches_[index], w_buffer, outline.w_shift());
    if (row == outline.top() || row == outline.bottom()) {
        std::fill_n(edge.begin(), count, std::uint8_t{1});
    } else {
        std::fill_n(edge.begin(), count, std::uint8_t{0});
        std::fill_n(edge.begin(), inside(span.left_end - x + 1), std::uint8_t{1});
        std::fill(edge.begin() + inside(span.right_begin - x), edge.begin() + count, std::uint8_t{1});
    }
    if (with_coverage) cover(outline, span);
}

// t de chaque point : celui de son centre entre deux abscisses. Les deux bouts
// restent à remplir.
SpanPoints::Stretch& SpanPoints::add_stretch(unsigned begin, unsigned end, int from_x16, int to_x16) noexcept {
    auto& stretch = stretches_[stretch_count_++];
    stretch.begin = begin;
    stretch.end = end;
    if (from_x16 == to_x16) {
        std::fill(position_.begin() + begin, position_.begin() + end, 0.0);
        return stretch;
    }
    const auto direction = to_x16 < from_x16 ? -1 : 1;
    const double width = (to_x16 - from_x16) * direction;
    const auto inverse = 1.0 / width;
    const double start = ((x + static_cast<int>(begin)) * 65'536 + 32'768 - from_x16) * direction;
    const auto step = 65'536.0 * direction;
    auto* const position = position_.data() + begin;
    for (unsigned index = 0; index < end - begin; ++index) {
        const auto offset = start + static_cast<int>(index) * step;
        const auto after = offset < 0.0 ? 0.0 : offset;
        const auto before = after < width ? after : width;
        position[index] = static_cast<std::int32_t>((before * unit + 0.5) * inverse);
    }
    return stretch;
}

void SpanPoints::place_depth(const Stretch& points, bool w_buffer, unsigned w_shift) noexcept {
    constexpr std::int32_t farthest = 0xff'ffff;
    const auto size = points.end - points.begin;
    const auto* const position = position_.data() + points.begin;
    auto* const out = depth.data() + points.begin;
    if (!w_buffer) {
        const auto base = static_cast<std::int32_t>(points.from.z_depth);
        const auto slope = (points.to.z_depth - points.from.z_depth) / unit;
        for (unsigned index = 0; index < size; ++index) {
            const auto value = base + static_cast<std::int32_t>(slope * position[index]);
            out[index] = static_cast<std::uint32_t>(std::clamp(value, 0, farthest));
        }
        return;
    }
    const auto product = points.from.w * points.to.w;
    const auto total = unit * points.to.w;
    const auto slope = points.from.w - points.to.w;
    for (unsigned index = 0; index < size; ++index) {
        const auto divisor = total + position[index] * slope;
        const auto w = static_cast<std::uint32_t>(large_quotient(product, divisor, 1.0 / divisor)) << w_shift;
        out[index] = std::min<std::uint32_t>(w, farthest);
    }
}

// Partielle seulement sur les points des bords, que trace aussi le polygone
// voisin ; par les deux bords, la somme moins 31. Un segment garde tous ses
// points, un polygone d'un point n'en a aucun (anti_aliasing.hpp).
void SpanPoints::cover(const PolygonOutline& outline, const RowSpan& span) noexcept {
    const auto dot = span.segment && outline.is_dot();
    std::fill_n(coverage.begin(), count, dot ? std::uint8_t{0} : full_coverage);
    if (span.segment) return;
    cover_edge(outline, span.left, span.first, span.left_end, 1);
    cover_edge(outline, span.right, span.right_begin, span.last, -1);
}

// Couverture des points d'un bord : 32 × (1/2 + d), d étant la distance du
// centre du point au bord, vers l'intérieur, à la verticale pour un bord en
// pente douce, à l'horizontale pour un autre.
void SpanPoints::cover_edge(const PolygonOutline& outline, const Crossing& crossing, int first, int last, int inward) noexcept {
    const auto &from = outline.from(crossing.edge), &to = outline.to(crossing.edge);
    const auto width = std::abs(to.x - from.x);
    const auto height = std::abs(to.y - from.y);
    if (width == 0 && (first * 65'536 + 32'768 - crossing.x16) * inward > 0) return;  // points entiers
    const double longest = std::max(width, height);
    const auto inverse = 1.0 / (2'048.0 * longest);
    const auto begin = std::max(first - x, 0);
    const auto end = std::min(last - x + 1, static_cast<int>(count));
    const auto start = (x * 65'536 + 32'768 - crossing.x16) * inward;
    for (auto index = begin; index < end; ++index) {
        const auto side = truncated_quotient(32'768.0 * longest + (start + index * 65'536.0 * inward) * height, inverse);
        auto& value = coverage[static_cast<unsigned>(index)];
        value = static_cast<std::uint8_t>(std::clamp(value + std::min(side, int{full_coverage}) - full_coverage, 0, int{full_coverage}));
    }
}

void SpanPoints::interpolate(unsigned begin, unsigned end) noexcept {
    if (stretch_count_ == 1) return interpolate(stretches_[0], begin, end);  // presque toujours
    for (unsigned index = 0; index < stretch_count_; ++index) {
        const auto& points = stretches_[index];
        const auto first = std::max(begin, points.begin);
        const auto last = std::min(end, points.end);
        if (first < last) interpolate(points, first, last);
    }
}

// Mêmes valeurs que `between`, à chaque t : (1 - t) × w_b × a_a + t × w_a × a_b
// = w_b × a_a + t × (w_a × a_b - w_b × a_a). Même w aux deux bouts : il se
// simplifie.
void SpanPoints::interpolate(const Stretch& points, unsigned begin, unsigned end) noexcept {
    const auto& from = points.from;
    const auto& to = points.to;
    const auto same_w = from.w == to.w;
    const auto weight_a = same_w ? 1.0 : to.w;
    const auto weight_b = same_w ? 1.0 : from.w;
    if (same_w) {
        std::fill(inverse_.begin() + begin, inverse_.begin() + end, 1.0 / unit);
    } else {
        const auto total = unit * weight_a;
        const auto slope = weight_b - weight_a;
        for (auto index = begin; index < end; ++index) inverse_[index] = 1.0 / (total + position_[index] * slope);
    }
    const auto each = [&](std::size_t attribute, auto& row, auto convert) {
        const auto base = unit * (weight_a * from.attributes[attribute]);
        const auto slope = weight_b * to.attributes[attribute] - weight_a * from.attributes[attribute];
        for (auto index = begin; index < end; ++index)
            row[index] = convert(truncated_quotient(base + position_[index] * slope, inverse_[index]));
    };
    const auto component = [](std::int32_t value) { return static_cast<std::uint8_t>(std::clamp(value, 0, 63)); };
    for (std::size_t index = 0; index < 3; ++index) {
        if (flat_) std::fill(color[index].begin() + begin, color[index].begin() + end, component(static_cast<std::int32_t>(from.attributes[index])));
        else each(index, color[index], component);
    }
    const auto coordinate = [](std::int32_t value) { return value; };
    each(3, s, coordinate);
    each(4, t, coordinate);
}

} // namespace ravenemu::nds
