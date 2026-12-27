#include "ppu/raster/drawing_forecast.hpp"

#include "ppu/raster/color_combiner.hpp"
#include "ppu/raster/edge_walker.hpp"

#include <algorithm>

namespace ravenemu::n64 {

std::uint32_t DrawingForecast::follow(CommandWords command) noexcept {
    area_count_ = 0;
    draws_ = false;
    switch (command_kind(command[0])) {
    case CommandKind::triangle:
    case CommandKind::rectangle: return follow_drawing(command);
    case CommandKind::load: follow_load(command[0]); return TextureMemory::size / 16U;
    case CommandKind::setting: break;
    }
    apply_setting(state_, command[0]);
    combiner_known_ = false;
    return 1;
}

std::uint32_t DrawingForecast::follow_drawing(CommandWords command) noexcept {
    const Primitive primitive = decode_edges(command, state_.modes.cycle_type);
    EdgeWalker walker(primitive, state_.scissor, state_.modes.cycle_type >= CycleType::copy);
    EdgeRow row;
    std::uint32_t points = 0;
    std::uint32_t first = ~0U; // premier et dernier points de l'image
    std::uint32_t last = 0;
    bool spills = false; // une ligne plus longue que l'image déborde sur la suivante
    while (walker.next(row)) {
        points += static_cast<std::uint32_t>(row.last - row.first + 1);
        const std::uint32_t line = static_cast<std::uint32_t>(row.y) * state_.color_image.width;
        first = std::min(first, line + static_cast<std::uint32_t>(row.first));
        last = std::max(last, line + static_cast<std::uint32_t>(row.last));
        spills = spills || static_cast<std::uint32_t>(row.last) >= state_.color_image.width;
    }
    draws_ = true;
    if (points != 0) {
        const auto& image = state_.color_image;
        // Deux lignes peuvent aussi se partager un octet, ou ses bits cachés.
        const bool shares_bytes = image.size == TexelSize::bits4 || (image.size == TexelSize::bits8 && image.width % 2U != 0);
        const std::uint32_t start = texel_bytes(image.size, first);
        add(image.address + start, texel_bytes(image.size, last) - start + 4U, true);
        const bool shades = state_.modes.cycle_type < CycleType::copy;
        mixes_lines_ = spills || shares_bytes || (shades && chains_points());
        if (shades && (state_.modes.depth_compare || state_.modes.depth_update)) {
            add((state_.depth_image & ~1U) + first * 2U, (last - first) * 2U + 2U, state_.modes.depth_update);
        }
    }
    return drawing_time(points);
}

bool DrawingForecast::chains_points() noexcept {
    if (!combiner_known_) {
        chains_points_ = ColorCombiner::chains_points(state_);
        combiner_known_ = true;
    }
    return chains_points_;
}

void DrawingForecast::follow_load(std::uint64_t word) noexcept {
    const TextureLoad area = decode_load(word);
    const auto source = texture_source(state_.texture_image, load_kind(word), area);
    if (source.bytes != 0) add(source.address, source.bytes, false);
}

// Un point par cycle, un tous les deux cycles, ou 64 bits d'un coup.
std::uint32_t DrawingForecast::drawing_time(std::uint32_t points) const noexcept {
    constexpr std::uint32_t setup = 32;
    switch (state_.modes.cycle_type) {
    case CycleType::one_cycle: return setup + points;
    case CycleType::two_cycles: return setup + points * 2U;
    default: return setup + ((points << static_cast<unsigned>(state_.color_image.size)) + 15U) / 16U;
    }
}

} // namespace ravenemu::n64
