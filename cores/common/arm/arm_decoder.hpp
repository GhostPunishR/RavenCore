#pragma once

#include <array>
#include <utility>

// Décodage des instructions ARM : une table de 4 096 fonctions, indexée par les
// bits 27-20 et 7-4 de l'instruction, calculée à la compilation pour chaque
// processeur. Classement d'après GBATEK, « ARM Instruction Summary ».
// Inclus par cpu.hpp.
namespace ravenemu::arm {

enum class ArmOp : std::uint8_t {
    data_immediate,
    data_shift_immediate,
    data_shift_register,
    status_read,
    status_write_register,
    status_write_immediate,
    branch_exchange,
    branch_link_exchange,  // ARMv5
    count_leading_zeros,   // ARMv5
    saturating,            // ARMv5TE
    breakpoint,            // ARMv5
    signed_multiply,       // ARMv5TE
    multiply,
    multiply_long,
    swap,
    halfword_transfer,
    single_transfer_immediate,
    single_transfer_register,
    block_transfer,
    branch,
    coprocessor_register,
    software_interrupt,
    undefined,
    // ARMv6K
    multiply_double_accumulate,
    exclusive,
    parallel,
    extend,
    pack,
    select,
    saturate,
    reverse,
    dual_multiply,
    high_multiply,
    sum_of_differences,
    float_instruction,
};

namespace detail {

// Espace « divers » : TST, TEQ, CMP et CMN sans S (bits 27-20 = 0001 0xx0).
constexpr ArmOp decode_arm_misc(std::uint32_t high, std::uint32_t low, Architecture arch) noexcept {
    const auto op = (high >> 1U) & 3U;  // bits 22-21
    if (low == 0x0) return (op & 1U) != 0 ? ArmOp::status_write_register : ArmOp::status_read;
    if (low == 0x1 && op == 1) return ArmOp::branch_exchange;
    if (arch == Architecture::armv4t) return ArmOp::undefined;
    if (low == 0x1 && op == 3) return ArmOp::count_leading_zeros;
    if (low == 0x3 && op == 1) return ArmOp::branch_link_exchange;
    // BXJ : sans Jazelle, un BX.
    if (low == 0x2 && op == 1 && arch == Architecture::armv6k) return ArmOp::branch_exchange;
    if (low == 0x5) return ArmOp::saturating;
    if (low == 0x7 && op == 1) return ArmOp::breakpoint;
    if ((low & 0x9U) == 0x8U) return ArmOp::signed_multiply;
    return ArmOp::undefined;
}

constexpr ArmOp decode_arm_group0(std::uint32_t high, std::uint32_t low, Architecture arch) noexcept {
    if (low == 0x9) {
        if (arch == Architecture::armv6k) {
            if (high == 0x04U) return ArmOp::multiply_double_accumulate;
            if ((high & 0xf8U) == 0x18U) return ArmOp::exclusive;
        }
        if ((high & 0xfcU) == 0x00U) return ArmOp::multiply;
        if ((high & 0xf8U) == 0x08U) return ArmOp::multiply_long;
        if ((high & 0xfbU) == 0x10U) return ArmOp::swap;
        return ArmOp::undefined;
    }
    if ((low & 0x9U) == 0x9U) return ArmOp::halfword_transfer;
    if ((high & 0xf9U) == 0x10U) return decode_arm_misc(high, low, arch);
    return (low & 1U) != 0 ? ArmOp::data_shift_register : ArmOp::data_shift_immediate;
}

// Espace « médias » de l'ARMv6 : bits 27-25 = 011, bit 4 à 1.
constexpr ArmOp decode_arm_media(std::uint32_t high, std::uint32_t low) noexcept {
    const auto operation = low >> 1U;
    const auto shifted = (low & 3U) == 1U;  // le bit 7 appartient au décalage
    switch (high) {
    case 0x61: case 0x62: case 0x63: case 0x65: case 0x66: case 0x67:
        return operation <= 4 || operation == 7 ? ArmOp::parallel : ArmOp::undefined;
    case 0x68:
        if (shifted) return ArmOp::pack;
        if (low == 0xb) return ArmOp::select;
        return low == 0x7 ? ArmOp::extend : ArmOp::undefined;
    case 0x6a: case 0x6e:
        if (shifted || low == 0x3) return ArmOp::saturate;
        return low == 0x7 ? ArmOp::extend : ArmOp::undefined;
    case 0x6b: case 0x6f:
        if (shifted) return ArmOp::saturate;
        if (low == 0xb || (low == 0x3 && high == 0x6b)) return ArmOp::reverse;
        return low == 0x7 ? ArmOp::extend : ArmOp::undefined;
    case 0x6c: return low == 0x7 ? ArmOp::extend : ArmOp::undefined;
    case 0x70: case 0x74: return operation < 4 ? ArmOp::dual_multiply : ArmOp::undefined;
    case 0x75: return operation < 2 || operation >= 6 ? ArmOp::high_multiply : ArmOp::undefined;
    case 0x78: return low == 0x1 ? ArmOp::sum_of_differences : ArmOp::undefined;
    default: return ArmOp::undefined;
    }
}

// `high` : bits 27-20 ; `low` : bits 7-4.
constexpr ArmOp decode_arm(std::uint32_t high, std::uint32_t low, Architecture arch) noexcept {
    const auto armv6 = arch == Architecture::armv6k;
    switch (high >> 5U) {
    case 0: return decode_arm_group0(high, low, arch);
    case 1:
        if ((high & 0xfbU) == 0x32U) return ArmOp::status_write_immediate;
        if ((high & 0xfbU) == 0x30U) return ArmOp::undefined;
        return ArmOp::data_immediate;
    case 2: return ArmOp::single_transfer_immediate;
    case 3:
        if ((low & 1U) == 0) return ArmOp::single_transfer_register;
        return armv6 ? decode_arm_media(high, low) : ArmOp::undefined;
    case 4: return ArmOp::block_transfer;
    case 5: return ArmOp::branch;
    case 6: return armv6 ? ArmOp::float_instruction : ArmOp::undefined;  // LDC, STC : la VFP seule les prend
    default:
        if ((high & 0x10U) != 0) return ArmOp::software_interrupt;
        if ((low & 1U) != 0) return ArmOp::coprocessor_register;          // MRC, MCR
        return armv6 ? ArmOp::float_instruction : ArmOp::undefined;  // CDP
    }
}

// Bits de l'instruction que sa fonction connaît à la compilation : code et S des
// calculs, P, U, B (ou S), W et L des accès, lien des sauts, type de décalage ou
// d'accès. Les entrées qui n'en diffèrent pas partagent la même fonction.
constexpr std::uint32_t arm_known_bits(ArmOp op) noexcept {
    switch (op) {
    case ArmOp::data_immediate: return 0x03f0'0000U;
    case ArmOp::data_shift_immediate:
    case ArmOp::data_shift_register: return 0x03f0'0070U;
    case ArmOp::halfword_transfer:
    case ArmOp::single_transfer_register: return 0x01f0'0060U;
    case ArmOp::single_transfer_immediate:
    case ArmOp::block_transfer: return 0x01f0'0000U;
    case ArmOp::branch: return 0x0100'0000U;
    case ArmOp::exclusive:
    case ArmOp::extend: return 0x0070'0000U;
    case ArmOp::parallel: return 0x0070'00e0U;
    default: return 0;
    }
}

} // namespace detail

template <Architecture Arch, Bus BusType>
template <ArmOp Op, std::uint32_t Bits>
void Cpu<Arch, BusType>::execute_arm(std::uint32_t opcode) {
    if constexpr (Op == ArmOp::data_immediate) arm_data_immediate<Bits>(opcode);
    else if constexpr (Op == ArmOp::data_shift_immediate) arm_data_shift_immediate<Bits>(opcode);
    else if constexpr (Op == ArmOp::data_shift_register) arm_data_shift_register<Bits>(opcode);
    else if constexpr (Op == ArmOp::status_read) arm_status_read(opcode);
    else if constexpr (Op == ArmOp::status_write_register) arm_status_write(opcode, regs.r[opcode & 15U]);
    else if constexpr (Op == ArmOp::status_write_immediate)
        arm_status_write(opcode, std::rotr(opcode & 0xffU, static_cast<int>(((opcode >> 8U) & 15U) * 2U)));
    else if constexpr (Op == ArmOp::branch_exchange) branch_exchange(regs.r[opcode & 15U]);
    else if constexpr (Op == ArmOp::branch_link_exchange) {
        const auto target = regs.r[opcode & 15U];
        regs.r[14] = current_ + 4;
        branch_exchange(target);
    } else if constexpr (Op == ArmOp::count_leading_zeros)
        write_register((opcode >> 12U) & 15U, static_cast<std::uint32_t>(std::countl_zero(regs.r[opcode & 15U])));
    else if constexpr (Op == ArmOp::saturating) arm_saturating(opcode);
    else if constexpr (Op == ArmOp::breakpoint) breakpoint();
    else if constexpr (Op == ArmOp::signed_multiply) arm_signed_multiply(opcode);
    else if constexpr (Op == ArmOp::multiply) arm_multiply(opcode);
    else if constexpr (Op == ArmOp::multiply_long) arm_multiply_long(opcode);
    else if constexpr (Op == ArmOp::swap) arm_swap(opcode);
    else if constexpr (Op == ArmOp::halfword_transfer) arm_halfword_transfer<Bits>(opcode);
    else if constexpr (Op == ArmOp::single_transfer_immediate) arm_single_transfer<Bits>(opcode, opcode & 0xfffU);
    else if constexpr (Op == ArmOp::single_transfer_register)
        arm_single_transfer<Bits>(opcode, shift_by_immediate<(Bits >> 5U) & 3U>(regs.r[opcode & 15U], (opcode >> 7U) & 31U).value);
    else if constexpr (Op == ArmOp::block_transfer) arm_block_transfer<Bits>(opcode);
    else if constexpr (Op == ArmOp::branch) arm_branch<Bits>(opcode);
    else if constexpr (Op == ArmOp::coprocessor_register) arm_coprocessor_register(opcode);
    else if constexpr (Op == ArmOp::software_interrupt) software_interrupt(opcode & 0x00ff'ffffU);
    else if constexpr (Op == ArmOp::multiply_double_accumulate) arm_multiply_double_accumulate(opcode);
    else if constexpr (Op == ArmOp::exclusive) arm_exclusive<Bits>(opcode);
    else if constexpr (Op == ArmOp::parallel) arm_parallel<Bits>(opcode);
    else if constexpr (Op == ArmOp::extend) arm_extend<Bits>(opcode);
    else if constexpr (Op == ArmOp::pack) arm_pack(opcode);
    else if constexpr (Op == ArmOp::select) arm_select(opcode);
    else if constexpr (Op == ArmOp::saturate) arm_saturate(opcode);
    else if constexpr (Op == ArmOp::reverse) arm_reverse(opcode);
    else if constexpr (Op == ArmOp::dual_multiply) arm_dual_multiply(opcode);
    else if constexpr (Op == ArmOp::high_multiply) arm_high_multiply(opcode);
    else if constexpr (Op == ArmOp::sum_of_differences) arm_sum_of_differences(opcode);
    else if constexpr (Op == ArmOp::float_instruction) {
        if (!arm_float(opcode)) undefined_instruction();
    } else undefined_instruction();
}

template <Architecture Arch, Bus BusType>
constexpr std::array<typename Cpu<Arch, BusType>::Handler, 4096> Cpu<Arch, BusType>::arm_handlers =
    []<std::uint32_t... Index>(std::integer_sequence<std::uint32_t, Index...>) {
        return std::array<Handler, sizeof...(Index)>{[] {
            constexpr auto op = detail::decode_arm(Index >> 4U, Index & 15U, Arch);
            constexpr auto bits = (((Index >> 4U) << 20U) | ((Index & 15U) << 4U)) & detail::arm_known_bits(op);
            return &call<&Cpu::template execute_arm<op, bits>>;
        }()...};
    }(std::make_integer_sequence<std::uint32_t, 4096>{});

} // namespace ravenemu::arm
