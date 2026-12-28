#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/geometry/shader_unit.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/memory_uses.hpp"

#include <array>
#include <cstdint>
#include <span>

// Lecture des sommets d'un tracé dans la mémoire : numéros, puis attributs rangés
// dans un à douze tableaux (GBATEK, « Vertex Attribute Arrays »).
namespace ravenemu::n3ds {

class VertexLoader {
public:
    static constexpr std::uint32_t attribute_limit = 12;
    using Attributes = std::array<Vector4, attribute_limit>;

    // `fixed` : valeurs des attributs qui ne viennent d'aucun tableau.
    VertexLoader(PhysicalMemory& memory, const GpuRegisters& registers, const Attributes& fixed, bool indexed);

    [[nodiscard]] std::uint32_t attribute_count() const noexcept { return attribute_count_; }
    // Numéro du sommet à cette position du tracé.
    [[nodiscard]] std::uint32_t index(std::uint32_t position) const noexcept;
    // Attributs de ce sommet. Ce qui sort de la mémoire vaut zéro.
    void load(std::uint32_t index, Attributes& attributes) const noexcept;

    // Zones de mémoire que lisent les `count` premières positions du tracé.
    void list_uses(std::uint32_t count, MemoryUses& uses) const;

private:
    enum class Type : std::uint8_t { signed_byte, unsigned_byte, signed_half, real };
    struct Element {
        std::uint8_t attribute{};
        Type type{};
        std::uint8_t components{};
        std::uint8_t offset{};
    };
    struct Array {
        std::uint32_t address{};
        std::span<const std::uint8_t> bytes;
        std::uint32_t stride{};
        std::uint32_t extent{};  // octets lus par sommet
        std::array<Element, attribute_limit> elements{};
        std::uint32_t element_count{};
    };

    void add_array(PhysicalMemory& memory, const GpuRegisters& registers, std::uint32_t number, std::uint64_t formats);

    std::array<Array, attribute_limit> arrays_{};
    std::uint32_t array_count_{};
    std::uint32_t attribute_count_{};
    const Attributes& fixed_;
    std::uint32_t index_address_{};
    std::span<const std::uint8_t> indices_;
    std::uint32_t first_{};
    bool indexed_{};
    bool wide_indices_{};
};

} // namespace ravenemu::n3ds
