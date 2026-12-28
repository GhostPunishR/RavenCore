#pragma once

#include <array>
#include <cstdint>

// Instruction d'un programme du processeur graphique, décodée une fois pour toutes
// avec son descripteur d'opérandes (GBATEK, « 3DS GPU Shader Instruction Set »).
namespace ravenemu::n3ds {

enum class ShaderOperation : std::uint8_t {
    add, dot3, dot4, dot_homogeneous, distance, exp2, log2, light, multiply, greater_equal, less, floor, maximum, minimum,
    reciprocal, reciprocal_root, move_address, move, multiply_add, compare,
    // Déroulement
    nop, end, break_loop, break_condition, call, call_condition, call_uniform, if_uniform, if_condition, loop,
    emit, set_emit, jump_condition, jump_uniform,
};

struct ShaderInstruction {
    struct Source {
        std::uint8_t index{};               // 0 à 15 : entrées ; 16 à 31 : temporaires ; à partir de 32 : constantes
        std::uint8_t relative{};            // 0 : sans décalage ; 1, 2 : a0.x, a0.y ; 3 : compteur de boucle
        bool negated{};
        std::array<std::uint8_t, 4> swizzle{0, 1, 2, 3};
    };
    ShaderOperation operation{ShaderOperation::nop};
    std::uint8_t destination{};             // 0 à 15 : sorties ; 16 à 31 : temporaires
    std::uint8_t mask{};                    // bit n : composante n écrite
    std::array<Source, 3> sources{};
    std::array<std::uint8_t, 2> comparisons{};

    // Déroulement
    std::uint16_t target{};
    std::uint8_t length{};
    std::uint8_t condition{};               // manière de réunir les deux drapeaux
    std::array<bool, 2> expected{};
    std::uint8_t uniform{};                 // booléen ou compteur entier
    std::uint8_t vertex{};                  // SETEMIT
    bool emits_primitive{};
    bool reversed{};
};

[[nodiscard]] ShaderInstruction decode_shader_instruction(std::uint32_t word, const std::array<std::uint32_t, 128>& descriptors) noexcept;

} // namespace ravenemu::n3ds
