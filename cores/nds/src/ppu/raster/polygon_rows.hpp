#pragma once

#include "ppu/raster/polygon_outline.hpp"
#include "ppu/raster/span_points.hpp"

#include <algorithm>

namespace ravenemu::nds {

struct RasterMode {
    bool w_buffer{};       // profondeur en W (SWAP_BUFFERS bit 1)
    bool with_coverage{};  // la couverture de chaque point
};

// Donne à `paint` les points du polygone, ligne par ligne, dans [row_begin,
// row_end[ : ceux-là mêmes que donne le polygone entier, pour un rendu par
// bandes. `rows` vient de `outline.rows()`, et ne sert qu'à une forme pleine.
template <typename Paint>
void each_row(const PolygonOutline& outline, const OutlineRows& rows, RasterMode mode, int row_begin, int row_end, SpanPoints& points,
              Paint paint) {
    if (outline.shape() == PolygonOutline::Shape::nothing) return;
    if (outline.shape() == PolygonOutline::Shape::line) {
        const auto coverage = mode.with_coverage && outline.is_dot() ? std::uint8_t{0} : full_coverage;
        for (const auto& dot : outline.line(row_begin, row_end)) {
            points.place(outline, dot, mode.w_buffer, coverage);
            paint(points);
        }
        return;
    }
    if (!rows.visible) {
        const auto dot = outline.dot();
        if (dot.y < row_begin || dot.y >= row_end) return;
        points.place(outline, dot, mode.w_buffer, mode.with_coverage ? std::uint8_t{0} : full_coverage);
        paint(points);
        return;
    }
    for (int row = std::max(rows.first, row_begin); row <= std::min(rows.last, row_end - 1); ++row) {
        const auto span = outline.row(row);
        if (std::max(span.first, 0) > std::min(span.last, static_cast<int>(render_width) - 1)) continue;
        points.place(outline, span, row, row == rows.first || row == rows.last, mode.w_buffer, mode.with_coverage);
        paint(points);
    }
}

} // namespace ravenemu::nds
