#pragma once

#include <array>
#include <utility>

// Décodage des instructions Thumb : une table de 1 024 fonctions, indexée par
// les bits 15-6 de l'instruction, calculée à la compilation pour chaque
// processeur. Inclus par cpu.hpp.
namespace ravenemu::arm {

namespace detail {

// Bits de l'instruction que sa fonction connaît à la compilation : le format et
// l'opération, sans les registres ni les immédiats.
constexpr std::uint32_t thumb_known_bits(std::uint32_t opcode) noexcept {
    switch (opcode >> 11U) {
    case 0x03:
    case 0x0a:
    case 0x0b: return 0xfe00U;                                  // ADD, SUB ; accès avec un registre
    case 0x08: return (opcode & 0x0400U) != 0 ? 0xff80U : 0xffc0U;  // registres hauts ; UAL
    case 0x16:
    case 0x17:
    case 0x1a:
    case 0x1b: return 0xff00U;  // PUSH, POP ; condition
    default: return 0xf800U;
    }
}

} // namespace detail

template <Architecture Arch, Bus BusType>
template <std::uint32_t Bits>
void Cpu<Arch, BusType>::execute_thumb(std::uint32_t opcode) {
    constexpr auto format = Bits >> 11U;
    if constexpr (format <= 0x03) thumb_shift_or_add<Bits>(opcode);
    else if constexpr (format <= 0x07) thumb_immediate<Bits>(opcode);
    else if constexpr (format == 0x08 && (Bits & 0x0400U) != 0) thumb_high_register<Bits>(opcode);
    else if constexpr (format == 0x08) thumb_alu<Bits>(opcode);
    else if constexpr (format == 0x09) {  // LDR Rd,[PC,#nn], PC lu comme (adresse + 4) AND NOT 2
        const auto value = load_word((regs.r[15] & ~2U) + (opcode & 0xffU) * 4U);
        bus_.internal(1);
        regs.r[(opcode >> 8U) & 7U] = value;
    } else if constexpr (format <= 0x0b) thumb_load_store<Bits>(opcode);
    else if constexpr (format <= 0x13) thumb_load_store_immediate<Bits>(opcode);
    else if constexpr (format <= 0x15) thumb_address<Bits>(opcode);
    else if constexpr (format <= 0x17) thumb_push_pop<Bits>(opcode);
    else if constexpr (format <= 0x19) thumb_multiple<Bits>(opcode);
    else if constexpr (format <= 0x1c) thumb_branch<Bits>(opcode);
    else thumb_long_branch<Bits>(opcode);
}

template <Architecture Arch, Bus BusType>
constexpr std::array<typename Cpu<Arch, BusType>::Handler, 1024> Cpu<Arch, BusType>::thumb_handlers =
    []<std::uint32_t... Index>(std::integer_sequence<std::uint32_t, Index...>) {
        return std::array<Handler, sizeof...(Index)>{
            &call<&Cpu::template execute_thumb<(Index << 6U) & detail::thumb_known_bits(Index << 6U)>>...};
    }(std::make_integer_sequence<std::uint32_t, 1024>{});

} // namespace ravenemu::arm
