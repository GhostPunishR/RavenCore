#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/geometry_pipeline.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/raster/rasterizer.hpp"
#include "ppu/work_budget.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>

// Processeur graphique PICA200 : il exécute des listes de commandes, qui écrivent dans
// ses registres ; certains lancent un tracé (GBATEK, « 3DS GPU Command Lists »).
namespace ravenemu::n3ds {

class GraphicsProcessor {
public:
    explicit GraphicsProcessor(PhysicalMemory& memory);
    GraphicsProcessor(const GraphicsProcessor&) = delete;
    GraphicsProcessor& operator=(const GraphicsProcessor&) = delete;

    // Exécute la liste posée à cette adresse physique ; faux si elle sort de la mémoire.
    bool run(std::uint32_t address, std::uint32_t size);
    // Écrit les octets du masque dans un registre, et en applique l'effet.
    void write(std::uint32_t number, std::uint32_t value, std::uint32_t byte_mask = 15);

    void set_log(std::function<void(std::string_view)> log) { rasterizer_.log = std::move(log); }

private:
    PhysicalMemory& memory_;
    GpuRegisters registers_{};
    WorkBudget budget_;
    Rasterizer rasterizer_{memory_, registers_, budget_};
    GeometryPipeline geometry_{memory_, registers_, budget_, rasterizer_};
    std::uint32_t jump_{};  // 1 ou 2 : la liste continue ailleurs
};

} // namespace ravenemu::n3ds
