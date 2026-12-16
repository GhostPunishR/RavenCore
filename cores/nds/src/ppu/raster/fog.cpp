#include "ppu/raster/fog.hpp"

#include "ppu/raster/texture_sampler.hpp"

namespace ravenemu::nds {

unsigned fog_density(const RenderRegisters& registers, std::uint32_t display_control, std::uint32_t depth) noexcept {
    const auto step = 0x400U >> ((display_control >> 8U) & 15U);
    const auto offset = registers.fog_offset();
    const auto value = depth >> 9U;
    unsigned density = 0;
    if (value < offset + step) {
        density = registers.fog_density(0);
    } else if (value >= offset + step * 32) {  // et toutes les valeurs au-delà de FOG_OFFSET quand le pas est nul
        density = registers.fog_density(31);
    } else {
        const auto index = (value - offset) / step - 1;  // borne[index] <= valeur < borne[index + 1]
        const auto low = static_cast<int>(registers.fog_density(index));
        const auto high = static_cast<int>(registers.fog_density(index + 1));
        const auto into = static_cast<int>(value - (offset + step * (index + 1)));
        density = static_cast<unsigned>(low + (high - low) * into / static_cast<int>(step));
    }
    return density == 127 ? 128 : density;
}

void apply_fog(RenderImage image, const RenderRegisters& registers, std::uint32_t display_control, unsigned row_begin,
               unsigned row_end) noexcept {
    const auto fog = registers.fog_color();
    const auto color = expand_color(fog & 0x7fffU);
    const auto alpha_only = (display_control & 0x40U) != 0;
    const auto first_boundary = registers.fog_offset() + (0x400U >> ((display_control >> 8U) & 15U));
    for (auto& pixel : image.subspan(row_begin * render_width, (row_end - row_begin) * render_width)) {
        if (!pixel.fog) continue;
        const auto density = fog_density(registers, display_control, pixel.depth);
        const auto mix = [&](unsigned target, unsigned value) { return static_cast<std::uint8_t>((target * density + value * (128 - density)) / 128); };
        if (!alpha_only)
            for (unsigned index = 0; index < 3; ++index) pixel.color[index] = mix(color[index], pixel.color[index]);
        const auto fog_alpha = (pixel.depth >> 9U) < first_boundary ? 31U : (fog >> 16U) & 31U;
        pixel.alpha = mix(fog_alpha, pixel.alpha);
    }
}

} // namespace ravenemu::nds
