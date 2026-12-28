#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/clipper.hpp"
#include "ppu/geometry/primitive_assembler.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/raster/drawing_settings.hpp"
#include "ppu/raster/painter.hpp"
#include "ppu/raster/triangle.hpp"
#include "ppu/work_budget.hpp"

#include <cstdint>
#include <span>

// Des triangles à l'image : relevé des réglages, découpe et mise à l'écran. Les pixels
// sont l'affaire du Painter.
namespace ravenemu::n3ds {

class Rasterizer final : public TriangleTarget {
public:
    Rasterizer(PhysicalMemory& memory, const GpuRegisters& registers, WorkBudget& budget)
        : registers_(registers), budget_(budget), settings_(memory), painter_(memory, budget) {}

    // Effets d'un registre qui vient d'être écrit.
    void write(std::uint32_t number, std::uint32_t value);
    // Le contenu de la mémoire a pu changer.
    void forget_textures() noexcept { painter_.forget_textures(); }
    void triangle(const Vertex& a, const Vertex& b, const Vertex& c) override;

    DrawingSettings::Log log;  // ce que le tracé ne sait pas faire

private:
    [[nodiscard]] bool project(const Vertex& vertex, ScreenVertex& output) const noexcept;
    void draw_polygon(std::span<const Vertex> polygon);
    void draw(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c);

    const GpuRegisters& registers_;
    WorkBudget& budget_;
    bool stale_{true};  // un registre a changé depuis le relevé des réglages
    DrawingSettings settings_;
    Clipper clipper_;
    PreparedTriangle prepared_;
    Painter painter_;
};

} // namespace ravenemu::n3ds
