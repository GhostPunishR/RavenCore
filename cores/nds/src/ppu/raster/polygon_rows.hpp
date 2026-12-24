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
// bandes.
template <typename Paint>
void each_row(const PolygonOutline& outline, RasterMode mode, int row_begin, int row_end, SpanPoints& points, Paint paint) {
    for (int row = std::max(outline.top(), row_begin); row <= std::min(outline.bottom(), row_end - 1); ++row) {
        const auto span = outline.row(row);
        if (std::max(span.first, 0) > std::min(span.last, static_cast<int>(render_width) - 1)) continue;
        points.place(outline, span, row, mode.w_buffer, mode.with_coverage);
        paint(points);
    }
}

} // namespace ravenemu::nds
