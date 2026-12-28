#pragma once

#include "arm/cpu.hpp"

#include <cstdint>

// Une instruction du programme, prête à être recompilée. Le Thumb est ramené aux
// instructions ARM qui font la même chose : le compilateur n'en connaît qu'un jeu.
namespace ravenemu::n3ds::recompiler {

// Drapeaux, dans l'ordre où l'ARM et l'ARM64 les rangent.
namespace flag {
inline constexpr std::uint32_t negative = 8;
inline constexpr std::uint32_t zero = 4;
inline constexpr std::uint32_t carry = 2;
inline constexpr std::uint32_t overflow = 1;
inline constexpr std::uint32_t all = 15;
} // namespace flag

inline constexpr std::uint32_t always = 14;  // condition

struct Instruction {
    enum class Kind : std::uint8_t {
        arm,             // `opcode`, sans tenir compte de sa condition
        branch,          // saut vers `target`, avec retour dans LR si `link`
        constant,        // R[`opcode`] = `target`
        unknown,         // laissée à l'interpréteur
    };
    Kind kind{Kind::unknown};
    bool thumb{};
    bool link{};
    // La suite du programme peut ne pas être l'instruction suivante.
    bool leaves{true};
    std::uint32_t condition{always};
    std::uint32_t opcode{};
    std::uint32_t address{};
    std::uint32_t size{4};
    std::uint32_t count{1};  // instructions du programme : deux pour un appel Thumb
    std::uint32_t target{};  // bit 0 : en Thumb
    std::uint32_t reads{flag::all};
    std::uint32_t writes{};         // toujours remplacés
    bool changes_flags{};           // peut-être remplacés
    std::uint32_t live{flag::all};  // drapeaux lus après elle, avant d'être remplacés

    // Ce que vaut R15 pour l'instruction, et l'adresse que garde un appel.
    [[nodiscard]] std::uint32_t pc() const noexcept { return address + (thumb ? 4U : 8U); }
    [[nodiscard]] std::uint32_t next() const noexcept { return (address + size) | (thumb ? 1U : 0U); }
};

[[nodiscard]] Instruction decode_arm(std::uint32_t address, std::uint32_t opcode) noexcept;
// `following` : le demi-mot suivant, pour les BL et BLX en deux moitiés.
[[nodiscard]] Instruction decode_thumb(std::uint32_t address, std::uint32_t opcode, std::uint32_t following) noexcept;

// Genre d'une instruction ARM, le même que pour l'interpréteur.
[[nodiscard]] constexpr arm::ArmOp operation_of(std::uint32_t opcode) noexcept {
    return arm::detail::decode_arm((opcode >> 20U) & 0xffU, (opcode >> 4U) & 15U, arm::Architecture::armv6k);
}

} // namespace ravenemu::n3ds::recompiler
