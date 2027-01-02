#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/clipper.hpp"
#include "ppu/geometry/primitive_assembler.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/memory_uses.hpp"
#include "ppu/raster/drawing_settings.hpp"
#include "ppu/raster/drawing_threads.hpp"
#include "ppu/raster/triangle.hpp"
#include "ppu/work_budget.hpp"

#include <cstdint>
#include <span>

// Des triangles à l'image : relevé des réglages, découpe et mise à l'écran. La peinture
// est confiée aux DrawingThreads ; ce qui doit rester dans l'ordre se décide ici, sans
// égard au nombre de fils.
namespace ravenemu::n3ds {

class Rasterizer final : public TriangleTarget {
public:
    Rasterizer(PhysicalMemory& memory, const GpuRegisters& registers, WorkBudget& budget, unsigned helpers)
        : registers_(registers), budget_(budget), settings_(memory), threads_(memory, helpers) {}

    // Effets d'un registre qui vient d'être écrit.
    void write(std::uint32_t number, std::uint32_t value);
    // Le contenu de la mémoire a pu changer.
    void forget_textures() noexcept;
    // La liste de commandes en cours se lit dans cette zone.
    void read_list(const MemoryUse& list);
    void begin(const MemoryUses& vertices) override;
    [[nodiscard]] bool keeps_vertices() override;
    void triangle(const Vertex& a, const Vertex& b, const Vertex& c) override;
    // Attend que tout soit peint.
    void finish();

    // Les autres réglages se relisent dans les registres.
    template <class Archive>
    void serialize(Archive& archive) {
        if constexpr (!Archive::loading) finish();
        archive(settings_.lighting, settings_.procedural, settings_.fog);
    }

    DrawingSettings::Log log;  // ce que le tracé ne sait pas faire

private:
    void configure();
    void order_drawing();
    void check_reads();
    void next_batch();
    [[nodiscard]] bool project(const Vertex& vertex, ScreenVertex& output) const noexcept;
    void draw_polygon(std::span<const Vertex> polygon);
    void draw(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c);
    void paint(std::uint64_t work);

    const GpuRegisters& registers_;
    WorkBudget& budget_;
    bool stale_{true};  // un registre a changé depuis le relevé des réglages
    bool unpaid_{};     // ce relevé reste à compter dans le travail
    DrawingSettings settings_;
    Clipper clipper_;
    PreparedTriangle prepared_;
    DrawingThreads threads_;

    // Zones de mémoire en jeu
    MemoryUses uses_;         // des réglages
    MemoryUses batch_uses_;   // du lot en cours
    MemoryUses unfinished_;   // dessinées, peut-être pas encore peintes
    MemoryUses drawn_;        // dessinées depuis que les textures ont été oubliées
    MemoryUses list_, reads_;  // lues par la liste, et par elle et ses sommets
    bool alone_{};            // chaque triangle doit être peint avant le suivant
    bool listed_{};           // les réglages sont dans le lot en cours
    std::uint32_t texture_age_{1};
};

} // namespace ravenemu::n3ds
