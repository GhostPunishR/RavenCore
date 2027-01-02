#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/primitive_assembler.hpp"
#include "ppu/geometry/shader_batch.hpp"
#include "ppu/geometry/shader_port.hpp"
#include "ppu/geometry/vertex.hpp"
#include "ppu/geometry/vertex_loader.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/work_budget.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <tuple>

// Des sommets en mémoire aux triangles : lecture, programme de sommets, programme de
// primitives s'il y en a un, assemblage (GBATEK, « Geometry Pipeline registers »).
namespace ravenemu::n3ds {

class GeometryPipeline final : private EmissionTarget {
public:
    GeometryPipeline(PhysicalMemory& memory, const GpuRegisters& registers, WorkBudget& budget, TriangleTarget& target)
        : memory_(memory), registers_(registers), budget_(budget), target_(target), assembler_(target) {}

    // Effets d'un registre qui vient d'être écrit.
    void write(std::uint32_t number, std::uint32_t value);

    template <class Archive>
    void serialize(Archive& archive) {
        archive(assembler_, vertex_port_, geometry_port_);
        archive(fixed_, fixed_words_, fixed_word_count_, immediate_, immediate_count_);
        archive(shaded_, shaded_count_, geometry_input_count_, geometry_vertex_count_, emitted_, mappings_, mapping_count_);
        archive.require(fixed_word_count_ < 3 && immediate_count_ < immediate_.size() && shaded_count_ <= shaded_.size());
        archive.require(geometry_input_count_ < 16 && mapping_count_ <= mappings_.size());
        archive.require(std::ranges::all_of(mappings_, &Mapping::valid));
    }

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
    // Dessine les positions à partir de `position`, un sommet après l'autre.
    void draw_each(const VertexLoader& loader, std::uint32_t position, std::uint32_t count);
    // Lit les sommets d'avance et les calcule par lots, avec le même résultat.
    void draw_ahead(const VertexLoader& loader, std::uint32_t count);
    void draw_variable_primitives(const VertexLoader& loader, std::uint32_t count);
    void prepare_outputs();
    void restart();

    void run(ShaderPort& port, std::uint32_t registers, EmissionTarget* target);
    // Passe un sommet dans le programme de sommets.
    void shade(const VertexLoader::Attributes& attributes, std::uint32_t count);
    // Les sommets du lot qui vient d'être calculé.
    void collect(std::span<Vertex> vertices) noexcept;
    void submit();
    void run_geometry_program();
    void emit(const ShaderOutputs& outputs, Emission emission) override;

    [[nodiscard]] bool has_geometry_program() const noexcept { return (registers_[gpu_register::geometry_config] & 3U) == 2; }
    [[nodiscard]] Primitive primitive() const noexcept {
        return static_cast<Primitive>(registers_[gpu_register::primitive_config] >> 8U & 3U);
    }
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
        template <class Archive>
        void serialize(Archive& archive) { archive(output, component, semantic); }
        [[nodiscard]] bool valid() const noexcept {
            return output < std::tuple_size_v<Outputs> && component < 4 && semantic < semantic::count;
        }
        std::uint8_t output{}, component{}, semantic{};
    };
    std::array<Mapping, 28> mappings_{};
    std::uint32_t mapping_count_{};
    std::array<Cached, 64> cache_{};
    ShaderBatch batch_{vertex_port_.unit};
    MemoryUses reads_;  // zones que lit le tracé en cours
};

} // namespace ravenemu::n3ds
