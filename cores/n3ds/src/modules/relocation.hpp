#pragma once

#include "kernel/result.hpp"

#include <cstdint>

// Une adresse à corriger dans le code ou les données d'un module, selon les règles de
// l'ABI ARM (« ELF for the ARM Architecture ») pour les types que la console accepte.
namespace ravenemu::n3ds {

enum class RelocationType : std::uint8_t {
    none = 0,
    absolute = 2,         // R_ARM_ABS32
    relative = 3,         // R_ARM_REL32
    thumb_call = 10,      // R_ARM_THM_PC22 : BL ou BLX, deux instructions de 16 bits
    call = 28,            // R_ARM_CALL : BL ou BLX
    jump = 29,            // R_ARM_JUMP24 : B, ou un saut conditionnel
    target = 38,          // R_ARM_TARGET1 : comme `absolute`
    exception_table = 42, // R_ARM_PREL31
};

struct Relocation {
    RelocationType type{};
    std::uint32_t place{};   // où écrire
    std::uint32_t symbol{};  // vers où ; le bit 0 dit du code Thumb
    std::uint32_t addend{};
};

// Corrige `word`, le mot qui est à sa place. Un type inconnu ou une adresse hors de
// portée laisse le mot tel quel.
[[nodiscard]] Result relocate(const Relocation& relocation, std::uint32_t& word) noexcept;

} // namespace ravenemu::n3ds
