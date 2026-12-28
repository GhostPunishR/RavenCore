#include "ppu/raster/shadow_map.hpp"

#include "ppu/small_float.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>

namespace ravenemu::n3ds {

namespace reg = gpu_register;

void ShadowDrawing::configure(const GpuRegisters& registers) noexcept {
    const auto config = registers[reg::shadow_penumbra];
    sum_ = float16(config & 0xffffU);
    opposite_ = float16(config >> 16U);
}

// La part de lumière d'un bord dépend de l'écart entre lui et l'obstacle déjà vu, et ne
// fait jamais que baisser.
std::uint8_t ShadowDrawing::penumbra(std::uint8_t light, std::uint32_t place, const ShadowTexel& texel) const noexcept {
    const auto divisor = sum_ + opposite_ * static_cast<float>(place) / static_cast<float>(texel.depth);
    const auto spread = static_cast<float>(light) / divisor;
    return spread < static_cast<float>(texel.light) ? static_cast<std::uint8_t>(std::max(spread, 0.0F) + 0.5F) : texel.light;
}

void ShadowDrawing::write(const FragmentBatch& batch, FragmentMask alive, const ColorBatch& colors, std::span<std::uint8_t> map) const noexcept {
    for (; alive != 0; alive &= alive - 1U) {
        const auto index = static_cast<std::size_t>(std::countr_zero(alive));
        auto* bytes = map.data() + std::size_t{batch.place[index]} * pixel::Rgba8::size;
        auto texel = ShadowTexel::of(pixel::Rgba8::read(bytes));
        const auto place = ShadowTexel::depth_of(batch.depth[index]);
        if (place >= texel.depth) continue;
        // Sans vert, un obstacle ; sinon, le bord d'une ombre, qui n'en est pas un.
        if (const auto light = colors.channel(1)[index]; light == 0) texel.depth = place;
        else texel.light = penumbra(light, place, texel);
        pixel::Rgba8::write(bytes, texel.color());
    }
}

} // namespace ravenemu::n3ds
