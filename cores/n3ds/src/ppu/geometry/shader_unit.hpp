#pragma once

#include "ppu/geometry/shader_flow.hpp"
#include "ppu/geometry/shader_instruction.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// Processeur des programmes de sommets et de primitives (GBATEK, « 3DS GPU Shader
// Instruction Set »). Ses calculs suivent les règles relevées sur la console : une
// multiplication par zéro donne zéro, même celle d'un infini. Ils gardent la
// précision de l'hôte, supérieure à ses 24 bits.
namespace ravenemu::n3ds {

using Vector4 = std::array<float, 4>;
using ShaderOutputs = std::array<Vector4, 16>;

// Ce qu'un programme de primitives envoie au tracé.
struct Emission {
    std::uint8_t vertex{};      // place dans la réserve de trois sommets
    bool primitive{};           // la réserve forme un triangle
    bool reversed{};            // dans l'autre sens
};
class EmissionTarget {
public:
    virtual ~EmissionTarget() = default;
    virtual void emit(const ShaderOutputs& outputs, Emission emission) = 0;
};

class ShaderUnit {
public:
    static constexpr std::uint32_t code_size = 4096;
    static constexpr std::uint32_t first_temporary = 16;
    static constexpr std::uint32_t first_constant = 32;
    static constexpr std::uint32_t constant_count = 96;

    ShaderUnit();

    // Remet à zéro tout ce qu'un programme peut lire, sauf les constantes.
    void clear_registers() noexcept;
    void write_code(std::uint32_t index, std::uint32_t word) noexcept;
    void write_descriptor(std::uint32_t index, std::uint32_t word) noexcept;
    [[nodiscard]] Vector4& input(std::uint32_t index) noexcept { return registers_[index & 15U]; }
    [[nodiscard]] Vector4& constant(std::uint32_t index) noexcept { return registers_[first_constant + index % constant_count]; }
    [[nodiscard]] const ShaderOutputs& outputs() const noexcept { return outputs_; }

    // Exécute le programme depuis `entry` jusqu'à sa fin ou jusqu'à `limit`
    // instructions, et renvoie leur nombre.
    std::uint32_t run(std::uint32_t entry, std::uint32_t limit, EmissionTarget* target = nullptr);

    // Entre deux programmes : les blocs ouverts sont oubliés à chaque départ.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(integers, booleans, registers_, outputs_, offsets_, flags_, code_, descriptors_);
        archive.require(std::ranges::all_of(offsets_, [](std::int32_t offset) { return offset >= -0x1'0000 && offset <= 0x1'0000; }));
        if constexpr (Archive::loading) forget_code();
    }

    LoopSettings integers{};
    std::uint32_t booleans{};

private:
    friend class ShaderBatch;  // le même programme, pour plusieurs sommets à la fois

    struct Decoded {
        ShaderInstruction instruction;
        std::uint32_t generation{};
    };

    void forget_code() noexcept;
    [[nodiscard]] const ShaderInstruction& fetch(std::uint32_t address);
    [[nodiscard]] Vector4 read(const ShaderInstruction::Source& source) const noexcept;
    [[nodiscard]] bool condition(const ShaderInstruction& instruction) const noexcept;
    void calculate(const ShaderInstruction& instruction) noexcept;
    void move_address(const ShaderInstruction& instruction) noexcept;
    // Décalage que donne une composante : les constantes tiennent sur sept bits, et
    // au-delà l'accès sort de toute façon.
    [[nodiscard]] static std::int32_t offset_of(float value) noexcept {
        return value == value ? static_cast<std::int32_t>(std::clamp(value, -512.0F, 512.0F)) : 0;
    }
    void compare(const ShaderInstruction& instruction) noexcept;
    // Condition d'une instruction de déroulement ; vraie pour celles qui n'en ont pas.
    [[nodiscard]] bool taken(const ShaderInstruction& instruction) const noexcept;

    // Entrées, temporaires et constantes, sous les numéros des opérandes.
    alignas(16) std::array<Vector4, first_constant + constant_count> registers_{};
    alignas(16) ShaderOutputs outputs_{};
    std::array<std::int32_t, 4> offsets_{};  // aucun, a0.x, a0.y, compteur de boucle
    std::array<bool, 2> flags_{};
    ShaderFlow flow_;

    std::array<std::uint32_t, code_size> code_{};
    std::array<std::uint32_t, 128> descriptors_{};
    std::vector<Decoded> decoded_;
    std::uint32_t generation_{1};
};

} // namespace ravenemu::n3ds
