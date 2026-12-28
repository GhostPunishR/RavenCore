#include "cpu/recompiler/instruction.hpp"

#include <array>

namespace ravenemu::n3ds::recompiler {
namespace {

using arm::ArmOp;
using arm::detail::sign_extend;

constexpr std::uint32_t move_status = 0x0ef1'fa10U;  // FMSTAT

// Drapeaux que lit chaque condition.
constexpr std::array<std::uint32_t, 16> condition_reads{
    flag::zero, flag::zero, flag::carry, flag::carry, flag::negative, flag::negative, flag::overflow, flag::overflow,
    flag::carry | flag::zero, flag::carry | flag::zero, flag::negative | flag::overflow, flag::negative | flag::overflow,
    flag::negative | flag::zero | flag::overflow, flag::negative | flag::zero | flag::overflow, 0, flag::all};

constexpr bool rotates_through_carry(std::uint32_t opcode) noexcept { return (opcode & 0xff0U) == 0x60U; }

// Calculs : ceux qui sont logiques laissent V, et C quand rien n'est décalé.
void describe_data(Instruction& instruction, ArmOp operation) noexcept {
    const auto opcode = instruction.opcode;
    const auto code = (opcode >> 21U) & 15U;
    const auto logical = ((0xf303U >> code) & 1U) != 0;
    const auto writes_register = code < 8 || code > 11;
    instruction.reads = 0;
    if (code >= 5 && code <= 7) instruction.reads = flag::carry;
    if (operation == ArmOp::data_shift_immediate && rotates_through_carry(opcode)) instruction.reads = flag::carry;
    if (((opcode >> 20U) & 1U) != 0) {
        const auto moves_carry = operation == ArmOp::data_immediate ? (opcode & 0xf00U) != 0
                                                                   : operation == ArmOp::data_shift_immediate && (opcode & 0xfe0U) != 0;
        instruction.writes = !logical ? flag::all : flag::negative | flag::zero | (moves_carry ? flag::carry : 0U);
        instruction.changes_flags = true;
    }
    instruction.leaves = writes_register && ((opcode >> 12U) & 15U) == 15;
}

void describe(Instruction& instruction) noexcept {
    const auto opcode = instruction.opcode;
    const auto operation = operation_of(opcode);
    const auto rd = (opcode >> 12U) & 15U;
    const auto load = ((opcode >> 20U) & 1U) != 0;
    switch (operation) {
    case ArmOp::data_immediate:
    case ArmOp::data_shift_immediate:
    case ArmOp::data_shift_register: describe_data(instruction, operation); break;
    case ArmOp::multiply:
    case ArmOp::multiply_long:
        instruction.reads = 0;
        instruction.writes = load ? flag::negative | flag::zero : 0;
        instruction.changes_flags = load;
        instruction.leaves = false;
        break;
    case ArmOp::single_transfer_register:
    case ArmOp::single_transfer_immediate:
        instruction.reads = operation == ArmOp::single_transfer_register && rotates_through_carry(opcode) ? flag::carry : 0;
        instruction.leaves = load && rd == 15;
        break;
    case ArmOp::block_transfer:
        instruction.reads = 0;
        instruction.leaves = load && (opcode & 0x8000U) != 0;
        break;
    case ArmOp::branch_exchange:
    case ArmOp::branch_link_exchange:
    case ArmOp::status_read:
    case ArmOp::status_write_register:
    case ArmOp::status_write_immediate:
    case ArmOp::breakpoint:
    case ArmOp::software_interrupt:
    case ArmOp::undefined: break;  // tous les drapeaux comptent
    case ArmOp::coprocessor_register:
        if (rd == 15 && load && (opcode & 0x0fff'ffffU) != move_status) break;
        instruction.reads = 0;
        instruction.changes_flags = (opcode & 0x0fff'ffffU) == move_status;
        instruction.writes = instruction.changes_flags ? flag::all : 0;
        instruction.leaves = false;
        break;
    default:  // ni drapeaux, ni saut
        instruction.reads = 0;
        instruction.leaves = false;
        break;
    }
    if (instruction.leaves) instruction.reads = flag::all;
}

// Une instruction conditionnelle peut ne rien écrire.
Instruction with_condition(Instruction instruction, std::uint32_t condition) noexcept {
    instruction.condition = condition;
    if (condition != always) {
        instruction.reads |= condition_reads[condition];
        instruction.writes = 0;
    }
    return instruction;
}

Instruction make_branch(std::uint32_t address, std::uint32_t size, bool thumb, std::uint32_t target, bool link) noexcept {
    Instruction instruction;
    instruction.kind = Instruction::Kind::branch;
    instruction.thumb = thumb;
    instruction.address = address;
    instruction.size = size;
    instruction.target = target;
    instruction.link = link;
    return instruction;
}

// L'instruction ARM équivalente d'une instruction Thumb, ou 0.
constexpr std::uint32_t alu_equivalent(std::uint32_t opcode) noexcept {
    const auto rd = opcode & 7U;
    const auto rs = (opcode >> 3U) & 7U;
    const auto data = [&](std::uint32_t code) { return 0xe010'0000U | (code << 21U) | (rd << 16U) | (rd << 12U) | rs; };
    const auto shift = [&](std::uint32_t type) { return 0xe1b0'0010U | (rd << 12U) | (rs << 8U) | (type << 5U) | rd; };
    switch ((opcode >> 6U) & 15U) {
    case 0x0: return data(0x0);
    case 0x1: return data(0x1);
    case 0x2: return shift(0);
    case 0x3: return shift(1);
    case 0x4: return shift(2);
    case 0x5: return data(0x5);
    case 0x6: return data(0x6);
    case 0x7: return shift(3);
    case 0x8: return 0xe110'0000U | (rd << 16U) | rs;
    case 0x9: return 0xe270'0000U | (rs << 16U) | (rd << 12U);
    case 0xa: return 0xe150'0000U | (rd << 16U) | rs;
    case 0xb: return 0xe170'0000U | (rd << 16U) | rs;
    case 0xc: return data(0xc);
    case 0xd: return 0xe010'0090U | (rd << 16U) | (rs << 8U) | rd;
    case 0xe: return data(0xe);
    default: return 0xe1f0'0000U | (rd << 12U) | rs;
    }
}

constexpr std::uint32_t high_register_equivalent(std::uint32_t opcode) noexcept {
    const auto rs = (opcode >> 3U) & 15U;
    const auto rd = (opcode & 7U) | ((opcode >> 4U) & 8U);
    switch ((opcode >> 8U) & 3U) {
    case 0: return 0xe080'0000U | (rd << 16U) | (rd << 12U) | rs;
    case 1: return 0xe150'0000U | (rd << 16U) | rs;
    case 2: return 0xe1a0'0000U | (rd << 12U) | rs;
    default: return ((opcode & 0x80U) != 0 ? 0xe12f'ff30U : 0xe12f'ff10U) | rs;
    }
}

constexpr std::uint32_t register_offset_equivalent(std::uint32_t opcode) noexcept {
    constexpr std::array<std::uint32_t, 8> forms{0xe780'0000U, 0xe180'00b0U, 0xe7c0'0000U, 0xe190'00d0U,
                                                 0xe790'0000U, 0xe190'00b0U, 0xe7d0'0000U, 0xe190'00f0U};
    return forms[(opcode >> 9U) & 7U] | (((opcode >> 3U) & 7U) << 16U) | ((opcode & 7U) << 12U) | ((opcode >> 6U) & 7U);
}

constexpr std::uint32_t immediate_offset_equivalent(std::uint32_t opcode) noexcept {
    const auto offset = (opcode >> 6U) & 31U;
    const auto registers = (((opcode >> 3U) & 7U) << 16U) | ((opcode & 7U) << 12U);
    const auto load = ((opcode >> 11U) & 1U) << 20U;
    switch (opcode >> 12U) {
    case 6: return 0xe580'0000U | load | registers | (offset * 4U);
    case 7: return 0xe5c0'0000U | load | registers | offset;
    case 8: return 0xe1c0'00b0U | load | registers | ((offset >> 3U) << 8U) | ((offset & 7U) << 1U);
    default: return 0xe58d'0000U | load | (((opcode >> 8U) & 7U) << 12U) | ((opcode & 0xffU) * 4U);
    }
}

// 0xB000 à 0xBFFF : pile, extensions et octets renversés.
constexpr std::uint32_t miscellaneous_equivalent(std::uint32_t opcode) noexcept {
    const auto list = opcode & 0xffU;
    const auto extra = (opcode & 0x100U) != 0;
    const auto registers = ((opcode & 7U) << 12U) | ((opcode >> 3U) & 7U);
    switch ((opcode >> 8U) & 15U) {
    case 0x0: return ((opcode & 0x80U) != 0 ? 0xe24d'df00U : 0xe28d'df00U) | (opcode & 0x7fU);
    case 0x4:
    case 0x5: return (opcode & 0x1ffU) == 0 ? 0 : 0xe92d'0000U | list | (extra ? 0x4000U : 0U);
    case 0xc:
    case 0xd: return (opcode & 0x1ffU) == 0 ? 0 : 0xe8bd'0000U | list | (extra ? 0x8000U : 0U);
    case 0x2: {
        constexpr std::array<std::uint32_t, 4> forms{0xe6bf'0070U, 0xe6af'0070U, 0xe6ff'0070U, 0xe6ef'0070U};
        return forms[(opcode >> 6U) & 3U] | registers;
    }
    case 0xa: {
        constexpr std::array<std::uint32_t, 4> forms{0xe6bf'0f30U, 0xe6bf'0fb0U, 0, 0xe6ff'0fb0U};
        const auto form = forms[(opcode >> 6U) & 3U];
        return form == 0 ? 0 : form | registers;
    }
    default: return 0;
    }
}

constexpr std::uint32_t multiple_equivalent(std::uint32_t opcode) noexcept {
    const auto base = (opcode >> 8U) & 7U;
    const auto list = opcode & 0xffU;
    if (list == 0) return 0;
    if (((opcode >> 11U) & 1U) == 0) return 0xe8a0'0000U | (base << 16U) | list;
    // La base relue l'emporte sur son avance.
    return (((list >> base) & 1U) != 0 ? 0xe890'0000U : 0xe8b0'0000U) | (base << 16U) | list;
}

constexpr std::uint32_t equivalent(std::uint32_t opcode) noexcept {
    const auto rd = opcode & 7U;
    const auto rs = (opcode >> 3U) & 7U;
    const auto high = (opcode >> 8U) & 7U;
    const auto value = opcode & 0xffU;
    switch (opcode >> 11U) {
    case 0x00:
    case 0x01:
    case 0x02: return 0xe1b0'0000U | (rd << 12U) | (((opcode >> 6U) & 31U) << 7U) | ((opcode >> 11U) << 5U) | rs;
    case 0x03:
        return ((opcode & 0x200U) != 0 ? 0xe050'0000U : 0xe090'0000U) | ((opcode & 0x400U) << 15U) | (rs << 16U) | (rd << 12U) |
               ((opcode >> 6U) & 7U);
    case 0x04: return 0xe3b0'0000U | (high << 12U) | value;
    case 0x05: return 0xe350'0000U | (high << 16U) | value;
    case 0x06: return 0xe290'0000U | (high << 16U) | (high << 12U) | value;
    case 0x07: return 0xe250'0000U | (high << 16U) | (high << 12U) | value;
    case 0x08: return (opcode & 0x400U) != 0 ? high_register_equivalent(opcode) : alu_equivalent(opcode);
    case 0x09: return 0xe59f'0000U | (high << 12U) | (value * 4U);
    case 0x0a:
    case 0x0b: return register_offset_equivalent(opcode);
    case 0x15: return 0xe28d'0f00U | (high << 12U) | value;
    case 0x16:
    case 0x17: return miscellaneous_equivalent(opcode);
    case 0x18:
    case 0x19: return multiple_equivalent(opcode);
    default: return opcode >> 11U <= 0x13U ? immediate_offset_equivalent(opcode) : 0;
    }
}

} // namespace

Instruction decode_arm(std::uint32_t address, std::uint32_t opcode) noexcept {
    const auto condition = opcode >> 28U;
    const auto offset = sign_extend((opcode & 0x00ff'ffffU) << 2U, 26);
    if (condition == 15) {
        if ((opcode & 0x0e00'0000U) == 0x0a00'0000U)
            return make_branch(address, 4, false, (address + 8U + offset + (((opcode >> 24U) & 1U) << 1U)) | 1U, true);
        Instruction instruction;
        instruction.address = address;
        instruction.opcode = opcode;
        // PLD, une simple indication de cache : MOV R0,R0 fait aussi peu.
        if ((opcode & 0x0d70'f000U) != 0x0550'f000U) return instruction;
        opcode = 0xe1a0'0000U;
    } else if ((opcode & 0x0e00'0000U) == 0x0a00'0000U) {
        return with_condition(make_branch(address, 4, false, (address + 8U + offset) & ~3U, ((opcode >> 24U) & 1U) != 0), condition);
    }
    Instruction instruction;
    instruction.kind = Instruction::Kind::arm;
    instruction.address = address;
    instruction.opcode = opcode;
    describe(instruction);
    return with_condition(instruction, opcode >> 28U);
}

Instruction decode_thumb(std::uint32_t address, std::uint32_t opcode, std::uint32_t following) noexcept {
    Instruction instruction;
    instruction.thumb = true;
    instruction.address = address;
    instruction.size = 2;
    const auto pc = address + 4U;
    const auto format = opcode >> 11U;
    if (format == 0x14) {  // ADD Rd,PC,#nn
        instruction.kind = Instruction::Kind::constant;
        instruction.opcode = (opcode >> 8U) & 7U;
        instruction.target = (pc & ~3U) + (opcode & 0xffU) * 4U;
        instruction.reads = 0;
        instruction.leaves = false;
        return instruction;
    }
    if (format == 0x1c) return make_branch(address, 2, true, (pc + sign_extend((opcode & 0x7ffU) << 1U, 12)) | 1U, false);
    if (format == 0x1a || format == 0x1b) {
        const auto condition = (opcode >> 8U) & 15U;
        if (condition >= always) return instruction;
        return with_condition(make_branch(address, 2, true, (pc + sign_extend((opcode & 0xffU) << 1U, 9)) | 1U, false), condition);
    }
    if (format == 0x1e && (following >> 11U == 0x1fU || following >> 11U == 0x1dU)) {
        const auto target = pc + (sign_extend(opcode & 0x7ffU, 11) << 12U) + ((following & 0x7ffU) << 1U);
        const auto stays = following >> 11U == 0x1fU;
        auto call = make_branch(address, 4, true, stays ? target | 1U : target & ~3U, true);
        call.count = 2;
        return call;
    }
    const auto replacement = equivalent(opcode);
    if (replacement == 0) return instruction;
    instruction.kind = Instruction::Kind::arm;
    instruction.opcode = replacement;
    describe(instruction);
    return instruction;
}

} // namespace ravenemu::n3ds::recompiler
