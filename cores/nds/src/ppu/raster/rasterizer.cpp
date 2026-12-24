#include "ppu/raster/rasterizer.hpp"

#include "ppu/raster/polygon_rows.hpp"

namespace ravenemu::nds {

std::vector<Fragment> rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer, bool full_size,
                                bool with_coverage, int row_begin, int row_end) {
    std::vector<Fragment> fragments;
    const PolygonOutline outline{ram, polygon, full_size};
    SpanPoints points;
    each_row(outline, outline.rows(), {w_buffer, with_coverage}, row_begin, row_end, points, [&](SpanPoints& row) {
        row.interpolate(0, row.count);
        for (unsigned index = 0; index < row.count; ++index) {
            Fragment fragment;
            fragment.x = row.x + static_cast<int>(index);
            fragment.y = row.y;
            fragment.depth = row.depth[index];
            for (std::size_t component = 0; component < 3; ++component) fragment.color[component] = row.color[component][index];
            fragment.s = row.s[index];
            fragment.t = row.t[index];
            fragment.edge = row.edge[index] != 0;
            fragment.coverage = with_coverage ? row.coverage[index] : full_coverage;
            fragments.push_back(fragment);
        }
    });
    return fragments;
}

} // namespace ravenemu::nds
