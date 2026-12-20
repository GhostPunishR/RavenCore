#include "ppu/raster/anti_aliasing.hpp"

namespace ravenemu::nds {

void anti_alias(RenderImage image, std::span<const CoveredPixel, render_width * render_height> covered, unsigned row_begin,
                unsigned row_end) noexcept {
    for (auto index = row_begin * render_width; index < row_end * render_width; ++index) {
        const auto& edge = covered[index];
        const unsigned coverage = edge.coverage;
        if (coverage >= full_coverage) continue;
        auto& pixel = image[index];
        if (edge.below_alpha == 0) {
            pixel.alpha = static_cast<std::uint8_t>(pixel.alpha * coverage / full_coverage);
            continue;
        }
        const auto rest = full_coverage - coverage;
        for (unsigned component = 0; component < 3; ++component)
            pixel.color[component] = static_cast<std::uint8_t>((pixel.color[component] * coverage + edge.below[component] * rest) / full_coverage);
        pixel.alpha = static_cast<std::uint8_t>((pixel.alpha * coverage + edge.below_alpha * rest) / full_coverage);
    }
}

} // namespace ravenemu::nds
