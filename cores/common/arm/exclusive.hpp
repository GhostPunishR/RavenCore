#pragma once

// Accès exclusifs de l'ARMv6K : LDREX, STREX et leurs variantes d'octet, de
// demi-mot et de double mot. LDREX retient une adresse ; STREX n'écrit que si
// elle est toujours retenue, et le dit dans Rd (0 : écrit, 1 : refusé). Le
// système efface la réservation à chaque changement de fil
// (`clear_exclusive`) : le programme recommence alors sa boucle. Inclus par
// cpu.hpp.
namespace ravenemu::arm {

template <Architecture Arch, Bus BusType>
template <std::uint32_t Bits>
void Cpu<Arch, BusType>::arm_exclusive(std::uint32_t opcode) {
    constexpr auto kind = (Bits >> 21U) & 3U;  // mot, double mot, octet, demi-mot
    constexpr auto load = ((Bits >> 20U) & 1U) != 0;
    constexpr std::uint32_t size = kind == 0 ? 4U : kind == 1 ? 8U : kind == 2 ? 1U : 2U;
    const auto address = regs.r[(opcode >> 16U) & 15U] & ~(size - 1U);
    const auto rd = (opcode >> 12U) & 15U;
    const auto rm = opcode & 15U;
    if (kind == 1 && ((load ? rd : rm) & 1U) != 0) {  // une paire commence à un registre pair
        undefined_instruction();
        return;
    }
    if constexpr (load) {
        exclusive_ = true;
        exclusive_address_ = address;
        std::uint32_t value{};
        if constexpr (size == 1) value = static_cast<std::uint32_t>(bus_.read8(address)) & 0xffU;
        else if constexpr (size == 2) value = static_cast<std::uint32_t>(bus_.read16(address)) & 0xffffU;
        else value = static_cast<std::uint32_t>(bus_.read32(address));
        bus_.internal(1);
        write_register(rd, value);
        if constexpr (size == 8) write_register(rd + 1U, static_cast<std::uint32_t>(bus_.read32(address + 4U)));
    } else {
        const auto accepted = exclusive_ && exclusive_address_ == address;
        exclusive_ = false;
        if (accepted) {
            if constexpr (size == 1) bus_.write8(address, regs.r[rm] & 0xffU);
            else if constexpr (size == 2) bus_.write16(address, regs.r[rm] & 0xffffU);
            else bus_.write32(address, regs.r[rm]);
            if constexpr (size == 8) bus_.write32(address + 4U, regs.r[rm + 1U]);
        }
        write_register(rd, accepted ? 0U : 1U);
    }
}

} // namespace ravenemu::arm
