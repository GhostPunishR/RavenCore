#include "ppu/raster/edge_marking.hpp"

#include "ppu/raster/texture_sampler.hpp"

namespace ravenemu::nds {

void mark_edges(RenderImage image, const RenderRegisters& registers, unsigned row_begin, unsigned row_end,
                std::span<CoveredPixel> covered) noexcept {
    const auto rear_id = (registers.clear_color() >> 24U) & 63U;
    const auto rear_depth = expand_depth(registers.clear_depth());
    for (unsigned y = row_begin; y < row_end; ++y)
        for (unsigned x = 0; x < render_width; ++x) {
            auto& pixel = image[y * render_width + x];
            if (!pixel.edge) continue;
            const auto differs = [&](int nx, int ny) {
                const auto outside = nx < 0 || ny < 0 || nx >= static_cast<int>(render_width) || ny >= static_cast<int>(render_height);
                const auto& other = image[outside ? 0 : static_cast<unsigned>(ny) * render_width + static_cast<unsigned>(nx)];
                const auto id = outside ? rear_id : other.polygon_id;
                const auto depth = outside ? rear_depth : other.depth;
                return id != pixel.polygon_id && pixel.depth < depth;
            };
            const auto ix = static_cast<int>(x);
            const auto iy = static_cast<int>(y);
            if (differs(ix, iy - 1) || differs(ix, iy + 1) || differs(ix - 1, iy) || differs(ix + 1, iy)) {
                pixel.color = expand_color(registers.edge_color(pixel.polygon_id >> 3U));
                if (!covered.empty()) covered[y * render_width + x].coverage = edge_marking_coverage;
            }
        }
}

} // namespace ravenemu::nds
