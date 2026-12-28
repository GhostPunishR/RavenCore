#include "cpu/recompiler/block_compiler.hpp"
#include "cpu/recompiler/host_registers.hpp"
#include "kernel/process_memory.hpp"

#include <array>
#include <bit>

// Accès à la mémoire. Le code lit lui-même la table des pages ; une page absente,
// une adresse mal alignée ou une suite à cheval sur deux pages reviennent à
// l'interpréteur, qui refait l'instruction ou arrête le programme.
namespace ravenemu::n3ds::recompiler {

using arm::ArmOp;

namespace {

constexpr unsigned register_at(std::uint32_t opcode, unsigned bit) noexcept { return (opcode >> bit) & 15U; }
constexpr bool bit_at(std::uint32_t opcode, unsigned bit) noexcept { return ((opcode >> bit) & 1U) != 0; }
constexpr bool writes_base(std::uint32_t opcode) noexcept { return !bit_at(opcode, 24) || bit_at(opcode, 21); }

} // namespace

void BlockCompiler::find_page(Host address, Host table, std::uint32_t align) {
    // Un seul test pour l'alignement et la limite de 1 Gio.
    code_.logic_value(Logic::bit_and, host::scratch, address, *logical_immediate(0xc000'0000U | align));
    leave_when(code_.jump_if_not_zero(host::scratch));
    code_.shift(host::scratch, address, Shift::lsr, 12);
    code_.load_at(Width::wide, host::scratch, table, host::scratch, true);
    leave_when(code_.jump_if_zero_wide(host::scratch));
    code_.extract(host::scratch2, address, 0, 12);
}

void BlockCompiler::find_words(Host address, Host table, unsigned words) {
    find_page(address, table, 3);
    if (words > 1) {
        code_.add_value(host::value, host::scratch2, words * 4U - 1U);
        leave_when(code_.jump_if_bit_set(host::value, 12));
    }
    code_.add_wide(host::scratch, host::scratch, host::scratch2);
}

void BlockCompiler::displace(Host destination, Host base, std::uint32_t amount, bool up) {
    if (up) code_.add_value(destination, base, amount);
    else code_.subtract_value(destination, base, amount);
}

bool BlockCompiler::read_constant(std::uint32_t address, unsigned rd) {
    if (address % 4U != 0 || !memory_.fixed_code(address) || !memory_.space().readable(address, 4)) return false;
    code_.set(rd, memory_.space().read<std::uint32_t>(address));
    return true;
}

Host BlockCompiler::address_of(const Instruction& instruction, const Offset& offset) {
    const auto opcode = instruction.opcode;
    const auto pre = bit_at(opcode, 24);
    const auto up = bit_at(opcode, 23);
    auto base = register_at(opcode, 16);
    if (base == 15) {
        // En Thumb, un accès relatif à R15 part d'une adresse alignée.
        const auto start = instruction.pc() & ~3U;
        if (offset.constant) {
            code_.set(host::target, up ? start + offset.value : start - offset.value);
            return host::target;
        }
        code_.set(host::target, start);
        base = host::target;
    }
    if (offset.constant) {
        if (offset.value == 0 && !writes_base(opcode)) return base;
        displace(host::target, base, offset.value, up);
    } else {
        const auto& [reg, shift, amount] = offset.shifted;
        if (up) code_.add(host::target, base, reg, shift, amount);
        else code_.subtract(host::target, base, reg, shift, amount);
    }
    return pre ? host::target : base;
}

BlockCompiler::Done BlockCompiler::translate_memory(const Instruction& instruction, ArmOp operation) {
    // R15 comme base ne s'écrit pas.
    if (operation != ArmOp::exclusive && register_at(instruction.opcode, 16) == 15 && writes_base(instruction.opcode))
        return Done::unsupported;
    switch (operation) {
    case ArmOp::halfword_transfer: return halfword_transfer(instruction);
    case ArmOp::block_transfer: return block_transfer(instruction);
    case ArmOp::exclusive: return exclusive(instruction);
    default: return single_transfer(instruction, operation);
    }
}

// LDR, STR, LDRB, STRB.
BlockCompiler::Done BlockCompiler::single_transfer(const Instruction& instruction, ArmOp operation) {
    const auto opcode = instruction.opcode;
    const auto by_register = operation == ArmOp::single_transfer_register;
    const auto byte = bit_at(opcode, 22);
    const auto load = bit_at(opcode, 20);
    const auto rn = register_at(opcode, 16);
    const auto rd = register_at(opcode, 12);
    if ((!load && rd == 15) || (byte && rd == 15) || (by_register && register_at(opcode, 0) == 15)) return Done::unsupported;
    Offset offset{!by_register, opcode & 0xfffU, {}};
    if (by_register) {
        offset.shifted = immediate_shift(register_at(opcode, 0), (opcode >> 5U) & 3U, (opcode >> 7U) & 31U);
        if (offset.shifted.shift == Shift::ror) offset.shifted = {plain(offset.shifted, host::scratch)};
    } else if (load && !byte && rn == 15 && rd != 15) {
        const auto start = instruction.pc() & ~3U;
        if (read_constant(bit_at(opcode, 23) ? start + offset.value : start - offset.value, rd)) return Done::next;
    }
    const auto address = address_of(instruction, offset);
    const auto width = byte ? Width::byte : Width::word;
    find_page(address, load ? host::reads : host::writes, byte ? 0 : 3);
    if (load) code_.load_at(width, rd == 15 ? host::value : rd, host::scratch, host::scratch2);
    else code_.store_at(width, rd, host::scratch, host::scratch2);
    // La valeur lue l'emporte sur la base avancée.
    if (writes_base(opcode) && !(load && rn == rd)) code_.move(rn, host::target);
    return rd == 15 ? branch_to(host::value, true, instruction.thumb) : Done::next;
}

// LDRH, STRH, LDRSB, LDRSH, LDRD et STRD.
BlockCompiler::Done BlockCompiler::halfword_transfer(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto by_register = !bit_at(opcode, 22);
    const auto rn = register_at(opcode, 16);
    const auto rd = register_at(opcode, 12);
    const auto kind = (opcode >> 5U) & 3U;
    const auto pair = !bit_at(opcode, 20) && kind >= 2;
    const auto load = bit_at(opcode, 20) || kind == 2;
    if (rd == 15 || (by_register && register_at(opcode, 0) == 15) || (pair && ((rd & 1U) != 0 || rd == 14))) return Done::unsupported;
    const Offset offset{!by_register, ((opcode >> 4U) & 0xf0U) | (opcode & 15U), {register_at(opcode, 0)}};
    const auto address = address_of(instruction, offset);
    const auto align = pair ? 7U : kind == 2 ? 0U : 1U;
    find_page(address, load ? host::reads : host::writes, align);
    if (pair) {
        code_.add_wide(host::scratch, host::scratch, host::scratch2);
        if (load) code_.load_pair(rd, rd + 1U, host::scratch, 0);
        else code_.store_pair(rd, rd + 1U, host::scratch, 0);
    } else if (!load) {
        code_.store_at(Width::half, rd, host::scratch, host::scratch2);
    } else if (kind == 1) {
        code_.load_at(Width::half, rd, host::scratch, host::scratch2);
    } else {
        code_.load_signed_at(kind == 2 ? Width::byte : Width::half, rd, host::scratch, host::scratch2);
    }
    const auto replaced = load && (rn == rd || (pair && rn == rd + 1U));
    if (writes_base(opcode) && !replaced) code_.move(rn, host::target);
    return Done::next;
}

// LDM et STM, sans la banque utilisateur ni le retour d'exception.
BlockCompiler::Done BlockCompiler::block_transfer(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto up = bit_at(opcode, 23);
    const auto load = bit_at(opcode, 20);
    const auto rn = register_at(opcode, 16);
    const auto list = opcode & 0xffffU;
    const auto to_pc = (list & 0x8000U) != 0;
    if (rn == 15 || list == 0 || bit_at(opcode, 22) || (!load && to_pc)) return Done::unsupported;
    const auto words = static_cast<unsigned>(std::popcount(list));
    const auto first = bit_at(opcode, 24) == up ? 4U : 0U;
    auto address = rn;
    if (up ? first != 0 : first != words * 4U) {
        displace(host::target, rn, up ? first : words * 4U - first, up);
        address = host::target;
    }
    find_words(address, load ? host::reads : host::writes, words);

    const auto last = 31U - static_cast<unsigned>(std::countl_zero(list));
    const auto in_list = ((list >> rn) & 1U) != 0;
    const auto write_back = bit_at(opcode, 21) && !(load && in_list && words != 1 && rn == last);
    const auto saves_base = write_back && load && in_list;
    if (saves_base) displace(host::target, rn, words * 4U, up);

    std::array<Host, 16> registers{};
    std::size_t count = 0;
    for (auto left = list; left != 0; left &= left - 1U) {
        const auto index = static_cast<Host>(std::countr_zero(left));
        registers[count++] = index == 15 ? host::value : index;
    }
    std::size_t index = 0;
    for (; index + 1 < count; index += 2) {
        const auto place = static_cast<int>(index * 4U);
        if (load) code_.load_pair(registers[index], registers[index + 1], host::scratch, place);
        else code_.store_pair(registers[index], registers[index + 1], host::scratch, place);
    }
    if (index < count) {
        if (load) code_.load(Width::word, registers[index], host::scratch, static_cast<std::uint32_t>(index * 4U));
        else code_.store(Width::word, registers[index], host::scratch, static_cast<std::uint32_t>(index * 4U));
    }
    if (saves_base) code_.move(rn, host::target);
    else if (write_back) displace(rn, rn, words * 4U, up);
    return to_pc ? branch_to(host::value, true, instruction.thumb) : Done::next;
}

// LDREX, STREX et leurs variantes d'octet, de demi-mot et de double mot.
BlockCompiler::Done BlockCompiler::exclusive(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto kind = (opcode >> 21U) & 3U;
    const auto load = bit_at(opcode, 20);
    const auto rn = register_at(opcode, 16);
    const auto rd = register_at(opcode, 12);
    const auto value = load ? rd : register_at(opcode, 0);
    const auto pair = kind == 1;
    if (rn == 15 || rd == 15 || value == 15 || (pair && ((value & 1U) != 0 || value == 14))) return Done::unsupported;
    const auto width = kind == 2 ? Width::byte : kind == 3 ? Width::half : Width::word;
    constexpr std::array<std::uint32_t, 4> align{3, 7, 0, 1};
    find_page(rn, load ? host::reads : host::writes, align[kind]);
    if (pair) code_.add_wide(host::scratch, host::scratch, host::scratch2);
    if (load) {
        code_.set(host::value, 1);
        code_.store(Width::byte, host::value, host::state, layout_.reservation);
        code_.store(Width::word, rn, host::state, layout_.reserved_address);
        if (pair) code_.load_pair(rd, rd + 1U, host::scratch, 0);
        else code_.load_at(width, rd, host::scratch, host::scratch2);
        return Done::next;
    }
    code_.load(Width::byte, host::value, host::state, layout_.reservation);
    code_.load(Width::word, host::target, host::state, layout_.reserved_address);
    code_.store(Width::byte, zero, host::state, layout_.reservation);
    const auto lost = code_.jump_if_zero(host::value);
    code_.logic(Logic::exclusive_or, host::target, host::target, rn);
    const auto elsewhere = code_.jump_if_not_zero(host::target);
    if (pair) code_.store_pair(value, value + 1U, host::scratch, 0);
    else code_.store_at(width, value, host::scratch, host::scratch2);
    code_.set(rd, 0);
    const auto done = code_.jump();
    code_.aim_here(lost);
    code_.aim_here(elsewhere);
    code_.set(rd, 1);
    code_.aim_here(done);
    return Done::next;
}

} // namespace ravenemu::n3ds::recompiler
