#include "gpu/raster/renderer.hpp"

#include "gpu/raster/rasterizer.hpp"
#include "gpu/raster/texture_blend.hpp"

#include <algorithm>

namespace ravenemu::nds {

namespace {

constexpr unsigned polygon_alpha(const geometry::Polygon& polygon) noexcept { return (polygon.attributes >> 16U) & 31U; }
constexpr unsigned texture_format(const geometry::Polygon& polygon) noexcept { return (polygon.texture >> 26U) & 7U; }

// Tracé avec les translucides : alpha de 1 à 30, ou texture A3I5 ou A5I3.
constexpr bool translucent(const geometry::Polygon& polygon, bool textures) noexcept {
    const auto alpha = polygon_alpha(polygon);
    const auto format = textures ? texture_format(polygon) : 0U;
    return (alpha != 0 && alpha != 31) || format == 1 || format == 6;
}

} // namespace

void Renderer::clear(const RenderRegisters& registers) noexcept {
    const auto color = registers.clear_color();
    Pixel pixel;
    pixel.color = expand_color(color);
    pixel.alpha = static_cast<std::uint8_t>((color >> 16U) & 31U);
    pixel.polygon_id = static_cast<std::uint8_t>((color >> 24U) & 63U);
    pixel.depth = expand_depth(registers.clear_depth());
    pixels_.fill(pixel);
}

void Renderer::render(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers, const Vram& vram) {
    clear(registers);
    const Frame frame{vram, registers, display_control};
    const auto textures = (display_control & 1U) != 0;
    for (const auto& polygon : ram.polygons)
        if (!translucent(polygon, textures)) draw(ram, polygon, frame);
    for (const auto& polygon : ram.polygons)
        if (translucent(polygon, textures)) draw(ram, polygon, frame);
}

// Couleur et alpha d'un point : texel et couleur du sommet mêlés selon le
// mode du polygone (texture_blend.hpp).
Shade Renderer::shade(const geometry::Polygon& polygon, const Fragment& fragment, unsigned alpha, const Frame& frame) noexcept {
    const auto mode = (polygon.attributes >> 4U) & 3U;
    const auto textured = (frame.display_control & 1U) != 0 && texture_format(polygon) != 0;
    const auto texel = textured ? sample_texture(frame.vram, polygon.texture, polygon.palette, fragment.s, fragment.t) : Texel{{63, 63, 63}, 31};
    if (mode == 1 && textured) return decal(texel, fragment.color, alpha);
    if (mode == 2) {
        const auto table = expand_color(frame.registers.toon_color(fragment.color[0] >> 1U));
        return toon(texel, table, alpha, (frame.display_control & 2U) != 0);
    }
    return modulation(texel, fragment.color, alpha);
}

void Renderer::draw(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, const Frame& frame) {
    const auto mode = (polygon.attributes >> 4U) & 3U;
    if (mode == 3) return;  // polygones d'ombre : pas encore
    const auto wireframe = polygon_alpha(polygon) == 0;
    const auto alpha = wireframe ? 31U : polygon_alpha(polygon);
    const auto equal_test = (polygon.attributes & 0x4000U) != 0;
    const auto translucent_depth = (polygon.attributes & 0x800U) != 0;
    const auto blending = (frame.display_control & 8U) != 0;
    // Test alpha : seuls les points d'alpha supérieur à ALPHA_TEST_REF, ou à 0.
    const auto reference = (frame.display_control & 4U) != 0 ? frame.registers.alpha_test() : 0U;
    for (const auto& fragment : rasterize(ram, polygon, (ram.swap_parameters & 2U) != 0)) {
        if (wireframe && !fragment.edge) continue;
        auto& pixel = pixels_[static_cast<std::size_t>(fragment.y) * width + static_cast<std::size_t>(fragment.x)];
        const auto passes = equal_test ? (fragment.depth + 0x200U >= pixel.depth && fragment.depth <= pixel.depth + 0x200U)
                                       : fragment.depth < pixel.depth;
        if (!passes) continue;
        const auto point = shade(polygon, fragment, alpha, frame);
        if (point.alpha <= reference) continue;
        if (point.alpha == 31 || !blending || pixel.alpha == 0) {
            pixel.color = point.color;
            pixel.alpha = point.alpha;
        } else {
            for (unsigned index = 0; index < 3; ++index)
                pixel.color[index] =
                    static_cast<std::uint8_t>((point.color[index] * (point.alpha + 1U) + pixel.color[index] * (31U - point.alpha)) / 32U);
            pixel.alpha = std::max(point.alpha, pixel.alpha);
        }
        if (point.alpha == 31 || translucent_depth) pixel.depth = fragment.depth;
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
