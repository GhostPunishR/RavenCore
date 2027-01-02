#pragma once

#include "ppu/geometry/shader_flow.hpp"
#include "ppu/geometry/shader_instruction.hpp"
#include "ppu/geometry/shader_unit.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

// Le programme de sommets, exécuté pour plusieurs sommets à la fois : une instruction
// n'est décodée qu'une fois pour tous, et le compilateur vectorise ses calculs.
//
// Les résultats sont ceux d'une ShaderUnit qui prendrait les sommets l'un après l'autre,
// remise à zéro avant chacun. Quand une condition les sépare, chaque groupe poursuit de
// son côté.
namespace ravenemu::n3ds {

class ShaderBatch {
public:
    static constexpr std::size_t lanes = 16;
    using Lanes = std::array<float, lanes>;  // une composante de chaque sommet
    using LaneMask = std::uint32_t;          // bit n : sommet n

    // Le programme, ses constantes et ses réglages restent ceux de cette unité.
    explicit ShaderBatch(ShaderUnit& unit) : unit_(unit) {}

    // Un tracé commence : les entrées que rien ne remplira valent zéro.
    void begin() noexcept { registers_ = {}; }
    void load(std::uint32_t input, std::size_t lane, const Vector4& value) noexcept {
        for (std::size_t component = 0; component < 4; ++component) registers_[input & 15U][component][lane] = value[component];
    }
    // Exécute le programme pour les `count` premiers sommets. Faux s'il est trop long
    // pour être calculé d'avance.
    [[nodiscard]] bool run(std::uint32_t entry, std::size_t count);

    // Instructions exécutées pour ce sommet.
    [[nodiscard]] std::uint32_t instructions(std::size_t lane) const noexcept { return instructions_[lane]; }
    [[nodiscard]] const Lanes& output(std::uint32_t number, std::uint32_t component) const noexcept { return outputs_[number][component]; }

private:
    using Operation = ShaderOperation;
    using Register = std::array<Lanes, 4>;
    // Sommets qui suivent le même chemin.
    struct Group {
        LaneMask lanes{};
        std::uint32_t address{};
        std::uint32_t done{};
        std::int32_t counter{};
        ShaderFlow flow;
    };

    [[nodiscard]] bool run_group() noexcept;
    void branch(const ShaderInstruction& instruction, std::uint32_t next) noexcept;
    [[nodiscard]] LaneMask condition(const ShaderInstruction& instruction) const noexcept;
    void calculate(const ShaderInstruction& instruction) noexcept;
    void move_address(const ShaderInstruction& instruction) noexcept;
    void compare(const ShaderInstruction& instruction) noexcept;
    // Composante d'un opérande, lue sur place ou préparée dans `room`.
    [[nodiscard]] const Lanes& operand(const ShaderInstruction::Source& source, unsigned component, Lanes& room) const noexcept;
    void read_constant(const ShaderInstruction::Source& source, std::size_t place, Lanes& room) const noexcept;
    void store(Lanes& target, const Lanes& values) const noexcept;
    // Écrit un résultat par composante, ou le premier dans toutes.
    void write(const ShaderInstruction& instruction, const Register& results, bool single) noexcept;
    class Operands;  // ceux d'une instruction
    static void scalar_product(Operation operation, Operands& read, Lanes& result) noexcept;

    ShaderUnit& unit_;
    alignas(16) std::array<Register, ShaderUnit::first_constant> registers_{};  // entrées, puis temporaires
    alignas(16) std::array<Register, 16> outputs_{};
    std::array<std::array<std::int32_t, lanes>, 2> offsets_{};  // a0.x, a0.y
    std::array<LaneMask, 2> flags_{};
    std::array<std::uint32_t, lanes> instructions_{};

    LaneMask all_{};
    Group group_;                       // celui qui s'exécute
    std::array<Group, lanes> waiting_;  // ceux qui attendent leur tour
    std::size_t waiting_count_{};
};

} // namespace ravenemu::n3ds
