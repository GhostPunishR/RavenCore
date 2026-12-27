#include "ppu/drawing_partition.hpp"

#include <algorithm>

namespace ravenemu::n64 {

void DrawingPartition::Range::add(const MemoryArea& area) noexcept {
    first = std::min(first, area.address);
    end = std::max(end, area.address + area.bytes);
}

bool DrawingPartition::meets(std::span<const std::uint32_t> blocks, const MemoryArea& area) const noexcept {
    const std::size_t end = std::min<std::size_t>((area.address + area.bytes + block_size - 1U) / block_size, blocks.size());
    for (std::size_t block = area.address / block_size; block < end; ++block) {
        if (blocks[block] == meeting_) return true;
    }
    return false;
}

void DrawingPartition::mark(std::vector<std::uint32_t>& blocks, const MemoryArea& area) noexcept {
    const std::size_t end = std::min<std::size_t>((area.address + area.bytes + block_size - 1U) / block_size, blocks.size());
    for (std::size_t block = area.address / block_size; block < end; ++block) blocks[block] = meeting_;
}

DrawingOrder DrawingPartition::follow(const DrawingForecast& forecast) noexcept {
    const auto areas = forecast.areas();
    if (areas.empty()) return {}; // un réglage, ou une figure hors du cadre
    const bool draws = forecast.draws();
    // À l'écart du reste : l'adresse d'une zone peut aussi se replier.
    bool isolated = std::ranges::any_of(areas, [](const MemoryArea& area) { return area.address + area.bytes > address_space; });
    bool meeting = after_isolated_;
    if (draws) {
        // Une autre image : ses lignes peuvent recouvrir celles de l'ancienne.
        meeting = meeting || forecast.target() != target_;
        target_ = forecast.target();
        Range color = color_;
        Range depth = depth_;
        color.add(areas[0]);
        if (areas.size() > 1) depth.add(areas[1]);
        isolated = isolated || forecast.mixes_lines() || color.overlaps(depth);
    }
    const auto& others = draws ? loaded_ : drawn_;
    meeting = meeting || isolated || std::ranges::any_of(areas, [&](const MemoryArea& area) { return meets(others, area); });
    if (meeting) {
        ++meeting_;
        color_ = depth_ = {};
        after_isolated_ = isolated;
    }
    if (draws) {
        color_.add(areas[0]);
        if (areas.size() > 1) depth_.add(areas[1]);
    }
    for (const MemoryArea& area : areas) mark(draws ? drawn_ : loaded_, area);
    return {.meeting = meeting, .alone = isolated && draws};
}

} // namespace ravenemu::n64
