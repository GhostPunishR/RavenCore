#include "ppu/raster/depth_unit.hpp"

#include "ppu/raster/depth_format.hpp"

#include <algorithm>
#include <cstdlib>

namespace ravenemu::n64 {

// Ce que la comparaison d'un point avec la mémoire apprend.
struct DepthUnit::Comparison {
    bool untouched; // rien n'a encore été tracé là
    bool in_front;
    bool farther; // derrière, à la tolérance près
    bool nearer;  // devant, à la tolérance près
    bool full;    // la figure et ce qui est déjà là couvrent le point entier
};

void DepthUnit::begin(std::int32_t slope_across, std::int32_t slope_down) noexcept {
    if (state_.modes.primitive_depth) {
        // Celle-ci est déjà une puissance de deux.
        step_code_ = depth_step_code(std::uint32_t{state_.primitive_depth_step} >> 1U);
        return;
    }
    step_code_ = depth_step_code(static_cast<std::uint32_t>(std::abs(slope_across >> 16) + std::abs(slope_down >> 16)));
}

void DepthUnit::test(FragmentBatch& batch) const noexcept {
    switch (state_.modes.depth_mode) {
    case DepthMode::opaque:
    case DepthMode::interpenetrating:
        keep_visible(batch, [](const Comparison& it) { return it.untouched | (it.full ? it.in_front : it.nearer); });
        break;
    case DepthMode::transparent: keep_visible(batch, [](const Comparison& it) { return it.untouched | it.in_front; }); break;
    case DepthMode::decal: keep_visible(batch, [](const Comparison& it) { return !it.untouched & it.farther & it.nearer; }); break;
    }
}

template <class Rule>
void DepthUnit::keep_visible(FragmentBatch& batch, Rule rule) const noexcept {
    const std::size_t count = batch.count;
    const unsigned step_code = step_code_;
    Lane<std::uint16_t> stored;
    Lane<std::uint8_t> hidden;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t at = address(batch.pixel[i]);
        stored[i] = ram_.read<std::uint16_t>(at);
        hidden[i] = ram_.hidden(at);
    }
    Lane<std::uint8_t> kept;
    std::size_t kept_count = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t compressed = std::uint32_t{stored[i]} >> 2U;
        const std::int32_t old_depth = expand_depth(compressed);
        const unsigned old_code = ((stored[i] & 3U) << 2U) | hidden[i];
        // Deux surfaces se touchent si leur écart tient dans la plus grande des
        // deux pentes, ou dans ce que perd la profondeur rangée en mémoire.
        const std::int32_t margin = std::max(8 << std::max(step_code, old_code), 1 << depth_shift(compressed >> 11U));
        const std::int32_t depth = batch.depth[i];
        Comparison it;
        it.untouched = old_depth == farthest_depth;
        it.in_front = depth < old_depth;
        it.farther = depth + margin >= old_depth;
        it.nearer = depth - margin <= old_depth;
        it.full = batch.coverage[i] + batch.memory_coverage[i] >= 8;
        batch.farther[i] = (it.farther | it.untouched) ? 1U : 0U;
        kept[kept_count] = static_cast<std::uint8_t>(i);
        kept_count += rule(it) ? 1U : 0U;
    }
    if (kept_count != count) batch.keep(kept, kept_count);
}

void DepthUnit::write(const FragmentBatch& batch, const Lane<std::uint8_t>& written) const noexcept {
    const unsigned step_code = step_code_;
    for (std::size_t i = 0; i < batch.count; ++i) {
        if (written[i] == 0) continue;
        const std::uint32_t at = address(batch.pixel[i]);
        const std::uint32_t value = (compress_depth(batch.depth[i]) << 2U) | (step_code >> 2U);
        ram_.write(at, static_cast<std::uint16_t>(value));
        ram_.write_hidden(at, static_cast<std::uint8_t>(step_code & 3U));
    }
}

} // namespace ravenemu::n64
