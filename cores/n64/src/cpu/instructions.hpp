#pragma once

#include "cpu/instruction_index.hpp"
#include "cpu/memory_access.hpp"

#include <type_traits>

// Les instructions du VR4300, une fonction par numéro (instruction_index.hpp) :
// `index` étant connu du compilateur, il ne reste de chaque `switch` que le bon
// cas. Un numéro absent lève « instruction réservée ».
namespace ravenemu::n64 {

template <unsigned index>
void Cpu::instruction(std::uint32_t op) noexcept {
    constexpr auto kind = instruction_kind(index);
    if constexpr (kind == InstructionKind::wide_computation || kind == InstructionKind::wide_memory) {
        if (!system_.wide_instructions()) return raise(Exception::reserved_instruction);
    }
    if constexpr (kind == InstructionKind::computation || kind == InstructionKind::wide_computation) compute<index>(op);
    else if constexpr (kind == InstructionKind::branch || kind == InstructionKind::float_branch) take_branch<index>(op);
    else if constexpr (kind == InstructionKind::memory || kind == InstructionKind::wide_memory || kind == InstructionKind::float_memory) access_memory<index>(op);
    else if constexpr (kind == InstructionKind::floating) {
        if (require_coprocessor(1) && !execute_float<index>(op)) raise(Exception::floating_point);
    } else execute_other<index>(op);
}

template <unsigned index>
void Cpu::compute(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto low_b = static_cast<std::uint32_t>(b);
    const auto signed_a = static_cast<std::int64_t>(a);
    const auto signed_b = static_cast<std::int64_t>(b);
    const auto target = rd(op);
    switch (index) {
    case 0x09: set_reg(rt(op), extend(static_cast<std::uint32_t>(a + immediate(op)))); break;
    case 0x0A: set_reg(rt(op), signed_a < static_cast<std::int64_t>(immediate(op)) ? 1U : 0U); break;
    case 0x0B: set_reg(rt(op), a < immediate(op) ? 1U : 0U); break;
    case 0x0C: set_reg(rt(op), a & (op & 0xFFFFU)); break;
    case 0x0D: set_reg(rt(op), a | (op & 0xFFFFU)); break;
    case 0x0E: set_reg(rt(op), a ^ (op & 0xFFFFU)); break;
    case 0x0F: set_reg(rt(op), extend(op << 16U)); break;
    case 0x19: set_reg(rt(op), a + immediate(op)); break;
    case special(0x00): set_reg(target, extend(low_b << shift(op))); break;
    case special(0x02): set_reg(target, extend(low_b >> shift(op))); break;
    // SRA décale les 64 bits du registre : les bits hauts entrent dans le résultat.
    case special(0x03): set_reg(target, extend(static_cast<std::uint32_t>(signed_b >> shift(op)))); break;
    case special(0x04): set_reg(target, extend(low_b << (a & 31U))); break;
    case special(0x06): set_reg(target, extend(low_b >> (a & 31U))); break;
    case special(0x07): set_reg(target, extend(static_cast<std::uint32_t>(signed_b >> (a & 31U)))); break;
    case special(0x0F): break; // SYNC : les accès sont déjà dans l'ordre
    case special(0x10): set_reg(target, high_); break;
    case special(0x11): high_ = a; break;
    case special(0x12): set_reg(target, low_); break;
    case special(0x13): low_ = a; break;
    case special(0x14): set_reg(target, b << (a & 63U)); break;
    case special(0x16): set_reg(target, b >> (a & 63U)); break;
    case special(0x17): set_reg(target, static_cast<std::uint64_t>(signed_b >> (a & 63U))); break;
    case special(0x18):
    case special(0x19): multiply(op); break;
    case special(0x1A):
    case special(0x1B): divide(op); break;
    case special(0x1C):
    case special(0x1D): multiply_wide(op); break;
    case special(0x1E):
    case special(0x1F): divide_wide(op); break;
    case special(0x21): set_reg(target, extend(static_cast<std::uint32_t>(a + b))); break;
    case special(0x23): set_reg(target, extend(static_cast<std::uint32_t>(a - b))); break;
    case special(0x24): set_reg(target, a & b); break;
    case special(0x25): set_reg(target, a | b); break;
    case special(0x26): set_reg(target, a ^ b); break;
    case special(0x27): set_reg(target, ~(a | b)); break;
    case special(0x2A): set_reg(target, signed_a < signed_b ? 1U : 0U); break;
    case special(0x2B): set_reg(target, a < b ? 1U : 0U); break;
    case special(0x2D): set_reg(target, a + b); break;
    case special(0x2F): set_reg(target, a - b); break;
    case special(0x38): set_reg(target, b << shift(op)); break;
    case special(0x3A): set_reg(target, b >> shift(op)); break;
    case special(0x3B): set_reg(target, static_cast<std::uint64_t>(signed_b >> shift(op))); break;
    case special(0x3C): set_reg(target, b << (shift(op) + 32U)); break;
    case special(0x3E): set_reg(target, b >> (shift(op) + 32U)); break;
    case special(0x3F): set_reg(target, static_cast<std::uint64_t>(signed_b >> (shift(op) + 32U))); break;
    default: break;
    }
}

inline void Cpu::branch(std::uint32_t op, bool taken) noexcept {
    // L'instruction qui suit un branchement s'exécute toujours, pris ou non.
    delay_slot_ = true;
    if (!taken) return;
    next_pc_ = current_pc_ + 4U + (immediate(op) << 2U);
    if (next_pc_ == current_pc_) skip_waiting_loop();
}

inline void Cpu::branch_likely(std::uint32_t op, bool taken) noexcept {
    if (taken) {
        branch(op, true);
        return;
    }
    // Non pris, un branchement « likely » saute aussi l'instruction suivante.
    pc_ = next_pc_;
    next_pc_ = pc_ + 4U;
}

inline void Cpu::jump_to(std::uint64_t target) noexcept {
    delay_slot_ = true;
    next_pc_ = target;
    if (target == current_pc_) skip_waiting_loop();
}

template <unsigned index>
void Cpu::take_branch(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto signed_a = static_cast<std::int64_t>(a);
    // Les formes « and link » notent l'adresse de retour même sans sauter.
    if constexpr (index == 0x03 || (index >= register_immediate(0x10) && index <= register_immediate(0x13))) set_reg(31, pc_ + 4U);
    switch (index) {
    case 0x02:
    case 0x03: jump_to(((current_pc_ + 4U) & ~std::uint64_t{0x0FFFFFFF}) | ((op & 0x03FFFFFFU) << 2U)); break;
    case 0x04: branch(op, a == b); break;
    case 0x05: branch(op, a != b); break;
    case 0x06: branch(op, signed_a <= 0); break;
    case 0x07: branch(op, signed_a > 0); break;
    case 0x14: branch_likely(op, a == b); break;
    case 0x15: branch_likely(op, a != b); break;
    case 0x16: branch_likely(op, signed_a <= 0); break;
    case 0x17: branch_likely(op, signed_a > 0); break;
    case special(0x08): jump_to(a); break;
    case special(0x09): {
        const auto link = pc_ + 4U;
        jump_to(a);
        set_reg(rd(op), link);
        break;
    }
    case register_immediate(0x00):
    case register_immediate(0x10): branch(op, signed_a < 0); break;
    case register_immediate(0x01):
    case register_immediate(0x11): branch(op, signed_a >= 0); break;
    case register_immediate(0x02):
    case register_immediate(0x12): branch_likely(op, signed_a < 0); break;
    case register_immediate(0x03):
    case register_immediate(0x13): branch_likely(op, signed_a >= 0); break;
    case float_format(0x08): {
        if (!require_coprocessor(1)) return;
        const bool taken = floats_.condition_met() == ((op & 0x10000U) != 0);
        (op & 0x20000U) != 0 ? branch_likely(op, taken) : branch(op, taken);
        break;
    }
    default: break;
    }
}

// Un accès aligné : ce qu'il transporte, et le registre qu'il sert.
template <unsigned index>
struct MemoryAccess {
    static constexpr bool writing = index == 0x28 || index == 0x29 || index == 0x2B || index == 0x39 || index == 0x3D || index == 0x3F;
    static constexpr bool floating = instruction_kind(index) == InstructionKind::float_memory;
    static constexpr bool signed_value = index == 0x20 || index == 0x21 || index == 0x23;
    static constexpr unsigned size = index == 0x20 || index == 0x24 || index == 0x28                                       ? 1
                                     : index == 0x21 || index == 0x25 || index == 0x29                                     ? 2
                                     : index == 0x35 || index == 0x37 || index == 0x3D || index == 0x3F                    ? 8
                                                                                                                           : 4;
    using Value = std::conditional_t<size == 1, std::uint8_t, std::conditional_t<size == 2, std::uint16_t, std::conditional_t<size == 4, std::uint32_t, std::uint64_t>>>;
};

template <unsigned index>
std::uint64_t Cpu::value_to_store(std::uint32_t op) const noexcept {
    using Access = MemoryAccess<index>;
    if constexpr (!Access::floating) return registers_[rt(op)];
    else if constexpr (Access::size == 4) return floats_.read_word(rt(op));
    else return floats_.read_double(rt(op));
}

template <unsigned index, class T>
void Cpu::receive(std::uint32_t op, T value) noexcept {
    using Access = MemoryAccess<index>;
    if constexpr (Access::floating && Access::size == 4) floats_.write_word(rt(op), value);
    else if constexpr (Access::floating) floats_.write_double(rt(op), value);
    else if constexpr (Access::signed_value) set_reg(rt(op), static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::make_signed_t<T>>(value))));
    else set_reg(rt(op), value);
}

template <unsigned index>
void Cpu::access_memory(std::uint32_t op) noexcept {
    using Access = MemoryAccess<index>;
    using Value = typename Access::Value;
    if constexpr (Access::floating) {
        if (!require_coprocessor(1)) return;
    }
    const auto address = registers_[rs(op)] + immediate(op);
    if constexpr (Access::writing) {
        static_cast<void>(store<Value>(address, value_to_store<index>(op)));
    } else {
        Value value{};
        if (load(address, value)) receive<index>(op, value);
    }
}

// Rend faux si une exception flottante est à lever.
template <unsigned index>
bool Cpu::execute_float(std::uint32_t op) noexcept {
    const auto target = rt(op);
    const auto source = rd(op);
    switch (index) {
    case float_format(0): set_reg(target, extend(floats_.read_word(source))); return true;
    case float_format(1): set_reg(target, floats_.read_double(source)); return true;
    case float_format(2): set_reg(target, extend(floats_.read_control(source))); return true;
    case float_format(4): floats_.write_word(source, static_cast<std::uint32_t>(registers_[target])); return true;
    case float_format(5): floats_.write_double(source, registers_[target]); return true;
    case float_format(6): return floats_.write_control(source, static_cast<std::uint32_t>(registers_[target]));
    default: return floats_.execute(op);
    }
}

// LL marque le début d'une modification, SC ne l'écrit que si rien (un retour
// d'exception) ne l'a interrompue. L'adresse n'est pas comparée.
template <class T>
void Cpu::load_linked(std::uint32_t op) noexcept {
    const auto address = registers_[rs(op)] + immediate(op);
    T value{};
    std::uint32_t physical = 0;
    if (!load(address, value) || !translate(address, Access::load, physical)) return;
    system_.set_load_linked(physical);
    linked_ = true;
    set_reg(rt(op), static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::make_signed_t<T>>(value))));
}

template <class T>
void Cpu::store_conditional(std::uint32_t op) noexcept {
    if (linked_ && !store<T>(registers_[rs(op)] + immediate(op), registers_[rt(op)])) return;
    set_reg(rt(op), linked_ ? 1U : 0U);
}

// Ce qui peut échouer autrement que par son adresse, ou change l'état du
// processeur lui-même.
template <unsigned index>
void Cpu::execute_other(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto signed_a = static_cast<std::int64_t>(a);
    const auto signed_b = static_cast<std::int64_t>(b);
    const auto value = immediate(op);
    constexpr bool wide = index == 0x18 || index == special(0x2C) || index == special(0x2E) || index == 0x1A || index == 0x1B || index == 0x2C
        || index == 0x2D || index == 0x34 || index == 0x3C;
    if constexpr (wide) {
        if (!system_.wide_instructions()) return raise(Exception::reserved_instruction);
    }
    switch (index) {
    case 0x08: add_checked(rt(op), a, value); break;
    case 0x18: add_checked_wide(rt(op), a, value); break;
    case special(0x20): add_checked(rd(op), a, b); break;
    case special(0x22): subtract_checked(rd(op), a, b); break;
    case special(0x2C): add_checked_wide(rd(op), a, b); break;
    case special(0x2E): subtract_checked_wide(rd(op), a, b); break;
    case special(0x0C): raise(Exception::system_call); break;
    case special(0x0D): raise(Exception::breakpoint); break;
    case special(0x30): trap_if(signed_a >= signed_b); break;
    case special(0x31): trap_if(a >= b); break;
    case special(0x32): trap_if(signed_a < signed_b); break;
    case special(0x33): trap_if(a < b); break;
    case special(0x34): trap_if(a == b); break;
    case special(0x36): trap_if(a != b); break;
    case register_immediate(0x08): trap_if(signed_a >= static_cast<std::int64_t>(value)); break;
    case register_immediate(0x09): trap_if(a >= value); break;
    case register_immediate(0x0A): trap_if(signed_a < static_cast<std::int64_t>(value)); break;
    case register_immediate(0x0B): trap_if(a < value); break;
    case register_immediate(0x0C): trap_if(a == value); break;
    case register_immediate(0x0E): trap_if(a != value); break;
    case 0x10: execute_system(op); break;
    case 0x12: execute_unused_coprocessor(op); break;
    case 0x1A: load_double_part(op, true); break;
    case 0x1B: load_double_part(op, false); break;
    case 0x22: load_word_part(op, true); break;
    case 0x26: load_word_part(op, false); break;
    case 0x2A: store_word_part(op, true); break;
    case 0x2C: store_double_part(op, true); break;
    case 0x2D: store_double_part(op, false); break;
    case 0x2E: store_word_part(op, false); break;
    case 0x2F: cache_operation(op); break;
    case 0x30: load_linked<std::uint32_t>(op); break;
    case 0x34: load_linked<std::uint64_t>(op); break;
    case 0x38: store_conditional<std::uint32_t>(op); break;
    case 0x3C: store_conditional<std::uint64_t>(op); break;
    case 0x32:
    case 0x36:
    case 0x3A:
    case 0x3E: static_cast<void>(require_coprocessor(2)); break; // rien au bout du coprocesseur 2
    default: raise(Exception::reserved_instruction); break;
    }
}

} // namespace ravenemu::n64
