#include "ppu/raster/drawing_settings.hpp"

#include "ppu/small_float.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

[[nodiscard]] constexpr std::int64_t signed_position(std::uint32_t value) noexcept {
    return static_cast<std::int32_t>(value << 22U) >> 22;
}

} // namespace

void DrawingSettings::configure(const GpuRegisters& registers, const Log& log) {
    combiner.configure(registers);
    fog.configure(registers);
    const auto operation = registers[reg::color_operation] & 3U;
    const auto alpha = registers[reg::alpha_test];
    alpha_tests = (alpha & 1U) != 0 && operation != 3;  // une carte d'ombre l'ignore
    alpha_comparison = static_cast<Comparison>(alpha >> 4U & 7U);
    alpha_reference = static_cast<std::uint8_t>(alpha >> 8U);

    lighting.configure(registers);
    lights = lighting.enabled() && (combiner.uses(ColorCombiner::light_primary) || combiner.uses(ColorCombiner::light_secondary));
    procedural.configure(registers);
    find_used_components(registers);

    const bool known = operation == 0 || operation == 3;  // image, ou carte d'ombre
    drawable = known && frame.configure(registers);
    if (log && !known) log("PICA200 : gaz non pris en charge");
    if (log && known && !drawable) log("PICA200 : image à dessiner hors de la mémoire");
    if (drawable) configure_view(registers);
}

void DrawingSettings::list_uses(MemoryUses& uses) const {
    for (std::size_t number = 0; number < texture_count; ++number)
        if (textures[number].enabled() && reads_texture(number)) textures[number].list_uses(uses);
    frame.list_uses(uses);
}

void DrawingSettings::find_used_components(const GpuRegisters& registers) {
    std::array<bool, semantic::count> needed{};
    const auto need = [&](std::size_t first, std::size_t count) { std::fill_n(needed.begin() + static_cast<std::ptrdiff_t>(first), count, true); };
    if (combiner.uses(ColorCombiner::primary)) need(semantic::color, 4);
    for (std::uint32_t number = 0; number < texture_count; ++number) {
        auto& texture = textures[number];
        texture.configure(registers, number);
        if (!texture.enabled() || !reads_texture(number)) continue;
        need(texture.coordinates(), 2);
        if (texture.type() != TextureUnit::Type::flat) need(semantic::texture_0_depth, 1);
    }
    if (procedural.enabled() && combiner.uses(ColorCombiner::texture_3)) need(procedural.coordinates(), 2);
    if (lights) {
        need(semantic::normal_frame, 4);
        if (lighting.uses_view()) need(semantic::view, 3);
    }
    used_count = 0;
    for (std::size_t number = 0; number < needed.size(); ++number)
        if (needed[number]) used[used_count++] = static_cast<std::uint8_t>(number);
}

void DrawingSettings::configure_view(const GpuRegisters& registers) {
    flat = (registers[reg::flat_color] & 1U) != 0;
    const auto culled = registers[reg::culling] & 3U;
    culling = culled == 1 ? Culling::front : culled == 2 ? Culling::back : Culling::none;
    scale_x = float24(registers[reg::viewport_width]);
    scale_y = float24(registers[reg::viewport_height]);
    const auto position = registers[reg::viewport_position];
    offset_x = static_cast<float>(signed_position(position));
    offset_y = static_cast<float>(signed_position(position >> 16U));
    depth_scale = float24(registers[reg::depth_scale]);
    depth_offset = float24(registers[reg::depth_offset]);
    depth_per_w = (registers[reg::depth_per_pixel] & 1U) == 0;
    clip_plane.reset();
    if ((registers[reg::clip_enable] & 1U) != 0) {
        const auto* plane = &registers[reg::clip_plane];
        clip_plane = ClipPlane{float24(plane[0]), float24(plane[1]), float24(plane[2]), float24(plane[3])};
    }

    visible = {0, 0, frame.width(), frame.height()};
    hole.reset();
    const auto begin = registers[reg::scissor_begin], end = registers[reg::scissor_end];
    const Rectangle scissor{begin & 0x3ffU, begin >> 16U & 0x3ffU, (end & 0x3ffU) + 1, (end >> 16U & 0x3ffU) + 1};
    switch (registers[reg::scissor_mode] & 3U) {
    case 1: hole = scissor; break;
    case 3: visible = {scissor.left, scissor.bottom, std::min(visible.right, scissor.right), std::min(visible.top, scissor.top)}; break;
    default: break;
    }
}

} // namespace ravenemu::n3ds
