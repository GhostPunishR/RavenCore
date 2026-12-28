#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/primitive_assembler.hpp"
#include "ppu/geometry/shader_port.hpp"
#include "ppu/geometry/vertex.hpp"
#include "ppu/geometry/vertex_loader.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/work_budget.hpp"

#include <array>
#include <cstdint>

// Des sommets en mémoire aux triangles : lecture, programme de sommets, programme de
// primitives s'il y en a un, assemblage (GBATEK, « Geometry Pipeline registers »).
namespace ravenemu::n3ds {

class GeometryPipeline final : private EmissionTarget {
public:
    GeometryPipeline(PhysicalMemory& memory, const GpuRegisters& registers, WorkBudget& budget, TriangleTarget& target)
        : memory_(memory), registers_(registers), budget_(budget), target_(target), assembler_(target) {}

    // Effets d'un registre qui vient d'être écrit.
    void write(std::uint32_t number, std::uint32_t value);

private:
    // Sorties d'un programme, les unes à la suite des autres sans celles qu'il n'a pas.
    using Outputs = std::array<Vector4, 16>;
    struct Cached {
        std::uint32_t index{};
        bool valid{};
        Vertex vertex{};
    };

    void write_fixed_attribute(std::uint32_t value);
    void draw(bool indexed);
    void draw_variable_primitives(const VertexLoader& loader, std::uint32_t count);
    void prepare_outputs();
    void restart();

    void run(ShaderPort& port, std::uint32_t registers, EmissionTarget* target);
    // Passe un sommet dans le programme de sommets.
    void shade(const VertexLoader::Attributes& attributes, std::uint32_t count);
    void submit();
    void run_geometry_program();
    void emit(const ShaderOutputs& outputs, Emission emission) override;

    [[nodiscard]] bool has_geometry_program() const noexcept { return (registers_[gpu_register::geometry_config] & 3U) == 2; }
    [[nodiscard]] Vertex to_vertex(const Outputs& outputs) const noexcept;
    static std::uint32_t pack(const ShaderOutputs& outputs, std::uint32_t mask, Outputs& packed) noexcept;

    PhysicalMemory& memory_;
    const GpuRegisters& registers_;
    WorkBudget& budget_;
    TriangleTarget& target_;
    PrimitiveAssembler assembler_;
    ShaderPort vertex_port_;
    ShaderPort geometry_port_;

    VertexLoader::Attributes fixed_{};
    std::array<std::uint32_t, 4> fixed_words_{};
    std::uint32_t fixed_word_count_{};
    VertexLoader::Attributes immediate_{};
    std::uint32_t immediate_count_{};

    Outputs shaded_{};
    std::uint32_t shaded_count_{};
    std::uint32_t geometry_input_count_{};   // attributs déjà donnés au programme de primitives
    std::uint32_t geometry_vertex_count_{};  // sommets déjà posés dans ses constantes
    std::array<Vertex, 4> emitted_{};

    // Sens de chaque sortie, relevé au début d'un tracé.
    struct Mapping {
        std::uint8_t output{}, component{}, semantic{};
    };
    std::array<Mapping, 28> mappings_{};
    std::uint32_t mapping_count_{};
    std::array<Cached, 64> cache_{};
    MemoryUses reads_;  // zones que lit le tracé en cours
};

} // namespace ravenemu::n3ds
