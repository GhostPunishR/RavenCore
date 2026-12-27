#pragma once

#include "memory/rdram_cells.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/render_state.hpp"

#include <cstdint>

// La comparaison et l'écriture des profondeurs.
namespace ravenemu::n64 {

class DepthUnit {
public:
    DepthUnit(RdramCells& ram, const RenderState& state) noexcept : ram_(ram), state_(state) {}

    // `slope_across` et `slope_down` : variation de la profondeur d'un point
    // au suivant, en s15.16.
    void begin(std::int32_t slope_across, std::int32_t slope_down) noexcept;

    // Remplit `farther` et retire du lot les points cachés. La couverture et
    // celle de la mémoire sont déjà connues.
    void test(FragmentBatch& batch) const noexcept;
    void write(const FragmentBatch& batch, const Lane<std::uint8_t>& written) const noexcept;

private:
    struct Comparison;
    template <class Rule>
    void keep_visible(FragmentBatch& batch, Rule rule) const noexcept;

    [[nodiscard]] std::uint32_t address(std::uint32_t pixel) const noexcept { return (state_.depth_image + pixel * 2U) & 0x00FFFFFEU; }

    RdramCells& ram_;
    const RenderState& state_;
    unsigned step_code_ = 0;
};

} // namespace ravenemu::n64
