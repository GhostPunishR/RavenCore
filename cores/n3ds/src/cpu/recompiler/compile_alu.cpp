#include "cpu/recompiler/block_compiler.hpp"
#include "cpu/recompiler/host_registers.hpp"

#include <bit>

// Calculs entre registres. Additions et soustractions règlent les mêmes drapeaux
// sur les deux architectures. Les opérations logiques, non : l'ARM y laisse V, et
// prend C du décalage. Cela ne se paie que si quelqu'un les lit ensuite.
namespace ravenemu::n3ds::recompiler {

using arm::ArmOp;

namespace {

enum Code : std::uint32_t { AND, EOR, SUB, RSB, ADD, ADC, SBC, RSC, TST, TEQ, CMP, CMN, ORR, MOV, BIC, MVN };

constexpr unsigned register_at(std::uint32_t opcode, unsigned bit) noexcept { return (opcode >> bit) & 15U; }
constexpr std::uint32_t constant_of(std::uint32_t opcode) noexcept {
    return std::rotr(opcode & 0xffU, static_cast<int>(((opcode >> 8U) & 15U) * 2U));
}
constexpr bool is_logical(std::uint32_t code) noexcept { return ((0xf303U >> code) & 1U) != 0; }
constexpr bool inverts(std::uint32_t code) noexcept { return code == BIC || code == MVN; }
constexpr Logic logic_of(std::uint32_t code) noexcept {
    if (code == AND || code == TST || code == BIC) return Logic::bit_and;
    return code == EOR || code == TEQ ? Logic::exclusive_or : Logic::bit_or;
}
constexpr bool writes_register(std::uint32_t code) noexcept { return code < TST || code > CMN; }

} // namespace

// Registre du programme ; R15 est connu à la compilation.
Host BlockCompiler::source(const Instruction& instruction, unsigned index, Host temporary) {
    if (index != 15) return index;
    code_.set(temporary, instruction.pc());
    return temporary;
}

Host BlockCompiler::plain(const Shifted& shifted, Host temporary) {
    if (shifted.amount == 0) return shifted.reg;
    code_.shift(temporary, shifted.reg, shifted.shift, shifted.amount);
    return temporary;
}

// Un décalage de 0 vaut 32 pour LSR et ASR, et RRX pour ROR.
BlockCompiler::Shifted BlockCompiler::immediate_shift(Host reg, std::uint32_t type, std::uint32_t amount) {
    if (amount != 0 || type == 0) return {reg, static_cast<Shift>(type), amount};
    if (type == 1) return {zero};
    if (type == 2) return {reg, Shift::asr, 31};
    code_.set_if(host::scratch2, 2);
    code_.join(host::scratch, host::scratch2, reg, 1);
    return {host::scratch};
}

// Seuls les 8 bits bas du registre comptent. Sur 64 bits, les décalages de 32 à
// 63 donnent ce que l'ARM attend ; au-delà, 63 convient encore. Le résultat est
// dans host::scratch, et le dernier bit sorti dans host::carry si `carry`.
Host BlockCompiler::shift_by_register(std::uint32_t opcode, bool carry) {
    const auto rm = register_at(opcode, 0);
    const auto type = static_cast<Shift>((opcode >> 5U) & 3U);
    constexpr auto amount = host::scratch2;
    constexpr auto result = host::scratch;
    code_.extract(amount, register_at(opcode, 8), 0, 8);
    if (type == Shift::ror) {
        code_.shift_by(result, rm, type, amount);
    } else {
        code_.extract(result, amount, 6, 2);
        const auto fits = code_.jump_if_zero(result);
        code_.set(amount, 63);
        code_.aim_here(fits);
        if (type == Shift::asr) code_.extend_word(result, rm);
        else code_.move(result, rm);
        if (carry) {
            // Un bit de plus, à gauche ou à droite, garde le dernier sorti.
            if (type != Shift::lsl) code_.shift_left_wide(host::value, result, 1);
            code_.shift_by_wide(host::value, type == Shift::lsl ? result : host::value, type, amount);
        }
        code_.shift_by_wide(result, result, type, amount);
    }
    if (!carry) return result;
    code_.set_if(host::carry, 2);
    const auto unchanged = code_.jump_if_zero(amount);
    if (type == Shift::ror) code_.extract(host::carry, result, 31, 1);
    else if (type == Shift::lsl) code_.shift_right_wide(host::carry, host::value, 32);
    else code_.move(host::carry, host::value);
    code_.aim_here(unchanged);
    return result;
}

BlockCompiler::Shifted BlockCompiler::operand(const Instruction& instruction, ArmOp operation) {
    const auto opcode = instruction.opcode;
    if (operation == ArmOp::data_shift_register) return {shift_by_register(opcode, false)};
    return immediate_shift(source(instruction, register_at(opcode, 0), host::scratch), (opcode >> 5U) & 3U, (opcode >> 7U) & 31U);
}

// Dernier bit sorti du décalage, dans host::carry.
void BlockCompiler::shifted_out(std::uint32_t opcode, ArmOp operation) {
    if (operation == ArmOp::data_immediate) {
        code_.set(host::carry, constant_of(opcode) >> 31U);
        return;
    }
    const auto type = (opcode >> 5U) & 3U;
    const auto amount = (opcode >> 7U) & 31U;
    const auto rm = register_at(opcode, 0);
    const auto bit = type == 0 ? 32U - amount : amount != 0 ? amount - 1U : type == 3 ? 0U : 31U;
    code_.extract(host::carry, rm, bit, 1);
}

BlockCompiler::Done BlockCompiler::translate_data(const Instruction& instruction, ArmOp operation) {
    const auto opcode = instruction.opcode;
    const auto code = (opcode >> 21U) & 15U;
    const auto rd = register_at(opcode, 12);
    const auto with_flags = ((opcode >> 20U) & 1U) != 0;
    const auto to_pc = writes_register(code) && rd == 15;
    if (with_flags && to_pc) return Done::unsupported;  // retour d'exception
    if (operation == ArmOp::data_shift_register &&
        (register_at(opcode, 0) == 15 || register_at(opcode, 8) == 15 || register_at(opcode, 16) == 15 || to_pc))
        return Done::unsupported;  // R15 y vaut 4 de plus
    const auto by_carry = with_flags && operation == ArmOp::data_shift_immediate && (opcode & 0xfe0U) != 0;
    if (by_carry && register_at(opcode, 0) == 15) return Done::unsupported;
    const auto destination = to_pc ? host::target : rd;
    if (is_logical(code)) {
        if (with_flags && live(flag::all)) logical(instruction, operation);
        else if (writes_register(code)) logical_result(instruction, operation, destination, false);
    } else if (writes_register(code) || live(flag::all)) {
        arithmetic(instruction, operation, writes_register(code) ? destination : zero, with_flags && live(flag::all));
    }
    return to_pc ? branch_to(host::target, false, instruction.thumb) : Done::next;
}

// Résultat d'une opération logique. Avec `with_flags`, N et Z sont réglés, C et V
// remis à zéro.
void BlockCompiler::logical_result(const Instruction& instruction, ArmOp operation, Host destination, bool with_flags) {
    const auto opcode = instruction.opcode;
    const auto code = (opcode >> 21U) & 15U;
    const auto moves = code == MOV || code == MVN;
    const auto inverted = inverts(code);
    const auto sets_flags = with_flags && logic_of(code) == Logic::bit_and;
    const auto kind = sets_flags ? Logic::bit_and_flags : logic_of(code);
    if (operation == ArmOp::data_immediate) {
        const auto value = inverted ? ~constant_of(opcode) : constant_of(opcode);
        if (moves) {
            code_.set(destination, value);
        } else {
            const auto left = source(instruction, register_at(opcode, 16), host::scratch2);
            if (const auto fields = logical_immediate(value)) {
                code_.logic_value(kind, destination, left, *fields);
            } else {
                code_.set(host::scratch, value);
                code_.logic(kind, destination, left, host::scratch);
            }
        }
    } else {
        const auto right = operand(instruction, operation);
        const auto left = moves ? zero : source(instruction, register_at(opcode, 16), host::scratch2);
        if (code == MOV) {
            if (right.amount == 0) code_.move(destination, right.reg);
            else code_.shift(destination, right.reg, right.shift, right.amount);
        } else {
            code_.logic(kind, destination, left, right.reg, right.shift, right.amount, inverted);
        }
    }
    if (with_flags && !sets_flags) code_.logic(Logic::bit_and_flags, zero, destination, destination);
}

void BlockCompiler::logical(const Instruction& instruction, ArmOp operation) {
    const auto opcode = instruction.opcode;
    const auto code = (opcode >> 21U) & 15U;
    const auto by_register = operation == ArmOp::data_shift_register;
    const auto moves_carry = operation == ArmOp::data_immediate ? (opcode & 0xf00U) != 0 : (opcode & 0xfe0U) != 0;
    const auto new_carry = live(flag::carry) && (by_register || moves_carry);
    const auto kept = (live(flag::carry) && !new_carry ? flag::carry : 0U) | (live(flag::overflow) ? flag::overflow : 0U);
    const auto destination = writes_register(code) ? register_at(opcode, 12) : host::value;
    if (kept == 0 && !new_carry) {
        // AND et BIC se contentent des drapeaux ; TST n'a pas besoin de résultat.
        const auto direct = code == TST ? zero : destination;
        logical_result(instruction, operation, direct, true);
        return;
    }
    if (kept != 0) code_.read_flags(host::flags);
    if (!by_register || !new_carry) {
        if (new_carry) shifted_out(opcode, operation);
        logical_result(instruction, operation, destination, false);
    } else {
        // Le résultat du décalage reste dans host::scratch : l'opération n'a plus
        // qu'un registre simple à prendre.
        const auto right = shift_by_register(opcode, true);
        const auto moves = code == MOV || code == MVN;
        code_.logic(logic_of(code), destination, moves ? zero : register_at(opcode, 16), right, Shift::lsl, 0, inverts(code));
    }
    merge_flags(destination, kept, new_carry);
}

// N et Z d'après `result` ; C et V gardés de host::flags selon `kept`, ou C pris
// dans host::carry.
void BlockCompiler::merge_flags(Host result, std::uint32_t kept, bool new_carry) {
    code_.logic(Logic::bit_and_flags, zero, result, result);
    code_.read_flags(host::scratch);
    if (kept != 0) {
        const auto first = (kept & flag::overflow) != 0 ? 28U : 29U;
        const auto count = kept == (flag::carry | flag::overflow) ? 2U : 1U;
        code_.extract(host::scratch2, host::flags, first, count);
        code_.insert(host::scratch, host::scratch2, first, count);
    }
    if (new_carry) code_.insert(host::scratch, host::carry, 29, 1);
    code_.write_flags(host::scratch);
}

// Additions et soustractions d'une constante, quand une instruction suffit.
bool BlockCompiler::arithmetic_value(std::uint32_t code, Host destination, Host left, std::uint32_t value, bool with_flags) {
    if (code != ADD && code != SUB && code != CMP && code != CMN) return false;
    auto adds = code == ADD || code == CMN;
    const auto fits = [](std::uint32_t wanted) { return wanted < 0x1000U || (wanted & 0xff00'0fffU) == 0; };
    if (!fits(value)) {
        // Soustraire l'opposé donne les mêmes drapeaux, sauf pour 0 et 2^31, déjà exclus.
        if (!fits(0U - value) || value == 0x8000'0000U) return false;
        value = 0U - value;
        adds = !adds;
    }
    const auto high = value >= 0x1000U;
    if (high) value >>= 12U;
    if (adds) code_.add_value(destination, left, value, high, with_flags);
    else code_.subtract_value(destination, left, value, high, with_flags);
    return true;
}

void BlockCompiler::arithmetic(const Instruction& instruction, ArmOp operation, Host destination, bool with_flags) {
    const auto opcode = instruction.opcode;
    const auto code = (opcode >> 21U) & 15U;
    const auto rn = register_at(opcode, 16);
    Shifted right{host::scratch};
    if (operation == ArmOp::data_immediate) {
        const auto value = constant_of(opcode);
        if (rn == 15 && !with_flags && (code == ADD || code == SUB)) {
            code_.set(destination, code == ADD ? instruction.pc() + value : instruction.pc() - value);
            return;
        }
        if (arithmetic_value(code, destination, source(instruction, rn, host::scratch2), value, with_flags)) return;
        if (value == 0) right.reg = zero;
        else code_.set(host::scratch, value);
    } else {
        right = operand(instruction, operation);
    }
    const auto left = source(instruction, rn, host::scratch2);
    const auto reversed = code == RSB || code == RSC;
    const auto with_carry = code >= ADC && code <= RSC;
    if (reversed || with_carry || right.shift == Shift::ror) right = {plain(right, host::scratch)};
    switch (code) {
    case ADD:
    case CMN: code_.add(destination, left, right.reg, right.shift, right.amount, with_flags); break;
    case SUB:
    case CMP: code_.subtract(destination, left, right.reg, right.shift, right.amount, with_flags); break;
    case RSB: code_.subtract(destination, right.reg, left, Shift::lsl, 0, with_flags); break;
    case ADC: code_.add_with_carry(destination, left, right.reg, with_flags); break;
    case SBC: code_.subtract_with_carry(destination, left, right.reg, with_flags); break;
    default: code_.subtract_with_carry(destination, right.reg, left, with_flags); break;
    }
}

} // namespace ravenemu::n3ds::recompiler
