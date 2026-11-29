#include "gpu/raster/renderer.hpp"

#include "gpu/raster/rasterizer.hpp"

#include <algorithm>

namespace ravenemu::nds {

namespace {

constexpr std::uint8_t expand(std::uint32_t five) noexcept { return static_cast<std::uint8_t>(five * 2 + (five + 31) / 32); }

constexpr unsigned polygon_alpha(const geometry::Polygon& polygon) noexcept { return (polygon.attributes >> 16U) & 31U; }
constexpr bool translucent(const geometry::Polygon& polygon) noexcept {
    const auto alpha = polygon_alpha(polygon);
    return alpha != 0 && alpha != 31;
}

} // namespace

void Renderer::clear(const RenderRegisters& registers) noexcept {
    const auto color = registers.clear_color();
    Pixel pixel;
    pixel.color = {expand(color & 31U), expand((color >> 5U) & 31U), expand((color >> 10U) & 31U)};
    pixel.alpha = static_cast<std::uint8_t>((color >> 16U) & 31U);
    pixel.polygon_id = static_cast<std::uint8_t>((color >> 24U) & 63U);
    pixel.depth = expand_depth(registers.clear_depth());
    pixels_.fill(pixel);
}

void Renderer::render(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers) {
    clear(registers);
    for (const auto& polygon : ram.polygons)
        if (!translucent(polygon)) draw(ram, polygon, display_control, registers);
    for (const auto& polygon : ram.polygons)
        if (translucent(polygon)) draw(ram, polygon, display_control, registers);
}

void Renderer::draw(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, std::uint32_t display_control,
                    const RenderRegisters& registers) {
    const auto mode = (polygon.attributes >> 4U) & 3U;
    if (mode == 3) return;  // polygones d'ombre : pas encore
    const auto wireframe = polygon_alpha(polygon) == 0;
    const auto alpha = wireframe ? 31U : polygon_alpha(polygon);
    const auto equal_test = (polygon.attributes & 0x4000U) != 0;
    const auto update_depth = alpha == 31 || (polygon.attributes & 0x800U) != 0;
    const auto blending = (display_control & 8U) != 0;
    const auto reference = (display_control & 4U) != 0 ? registers.alpha_test() : 0U;
    if (alpha <= reference) return;  // test alpha : l'alpha du polygone ne varie pas encore
    for (const auto& fragment : rasterize(ram, polygon, (ram.swap_parameters & 2U) != 0)) {
        if (wireframe && !fragment.edge) continue;
        auto& pixel = pixels_[static_cast<std::size_t>(fragment.y) * width + static_cast<std::size_t>(fragment.x)];
        const auto passes = equal_test ? (fragment.depth + 0x200U >= pixel.depth && fragment.depth <= pixel.depth + 0x200U)
                                       : fragment.depth < pixel.depth;
        if (!passes) continue;
        if (alpha == 31 || !blending || pixel.alpha == 0) {
            pixel.color = fragment.color;
            pixel.alpha = static_cast<std::uint8_t>(alpha);
        } else {
            for (unsigned index = 0; index < 3; ++index)
                pixel.color[index] = static_cast<std::uint8_t>((fragment.color[index] * (alpha + 1) + pixel.color[index] * (31 - alpha)) / 32);
            pixel.alpha = static_cast<std::uint8_t>(std::max<unsigned>(alpha, pixel.alpha));
        }
        if (update_depth) pixel.depth = fragment.depth;
        pixel.polygon_id = static_cast<std::uint8_t>((polygon.attributes >> 24U) & 63U);
    }
}

void Renderer::line(unsigned row, std::span<std::uint16_t, width> out) const noexcept {
    for (unsigned x = 0; x < width; ++x) {
        const auto& pixel = pixels_[row * width + x];
        if (pixel.alpha == 0) {
            out[x] = transparent;
            continue;
        }
        out[x] = static_cast<std::uint16_t>((pixel.color[0] >> 1U) | ((pixel.color[1] >> 1U) << 5U) | ((pixel.color[2] >> 1U) << 10U));
    }
}

} // namespace ravenemu::nds
