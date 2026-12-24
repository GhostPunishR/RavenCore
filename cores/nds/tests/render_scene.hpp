#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/vram.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Scène de rendu des tests des effets 3D : polygones posés à la main dans la
// RAM de rendu, coordonnées de l'écran 3D ((0, 0) en bas à gauche), lus en
// (x, ligne depuis le haut).
namespace ravenemu::nds::testing {

using Color = std::array<std::uint8_t, 3>;

constexpr std::uint32_t opaque_attributes(unsigned id) { return 0xc0U | (31U << 16U) | (id << 24U); }

// Sens que le moteur de géométrie donne aux sommets : celui des trois premiers,
// ou de tous s'ils sont alignés (signe de l'aire).
inline bool clockwise(const std::vector<std::pair<int, int>>& points) {
    const auto area = [&](std::size_t count) {
        int sum = 0;
        for (std::size_t index = 0; index < count; ++index) {
            const auto& a = points[index];
            const auto& b = points[(index + 1) % count];
            sum += a.first * b.second - b.first * a.second;
        }
        return sum;
    };
    const auto first = area(3);
    return (first != 0 ? first : area(points.size())) < 0;
}

struct RenderScene {
    geometry::PolygonRam ram;
    RenderRegisters registers;
    Renderer renderer;
    Vram vram;

    RenderScene() { registers.write(0x354 - 0x320, 0x7fff, 0xffffU); }

    void polygon(const std::vector<std::pair<int, int>>& points, std::uint32_t attributes, Color color = {63, 63, 63}, std::int32_t z = 0) {
        geometry::Polygon polygon;
        polygon.attributes = attributes;
        polygon.clockwise = clockwise(points);
        for (const auto& [x, y] : points) {
            geometry::Vertex vertex;
            vertex.screen_x = x;
            vertex.screen_y = y;
            vertex.clip = {0, 0, z, 4096};
            vertex.color = color;
            polygon.vertices[polygon.count++] = static_cast<std::uint16_t>(ram.vertices.size());
            ram.vertices.push_back(vertex);
        }
        ram.polygons.push_back(polygon);
    }
    // Rectangle de (x0, y0) à (x1, y1), coordonnées de l'écran 3D.
    void rectangle(int x0, int y0, int x1, int y1, std::uint32_t attributes, Color color = {63, 63, 63}, std::int32_t z = 0) {
        polygon({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, attributes, color, z);
    }
    void render(std::uint32_t display_control) { renderer.render(ram, display_control, registers, vram); }
    [[nodiscard]] const Renderer::Pixel& at(unsigned x, unsigned row) const { return renderer.pixel(x, row); }
};

} // namespace ravenemu::nds::testing
