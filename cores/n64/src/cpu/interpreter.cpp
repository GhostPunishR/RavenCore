#include "cpu/memory_access.hpp"

// Boucle d'exécution et décodage des instructions. Chaque groupe a sa fonction ;
// un code absent d'un groupe lève « instruction réservée ».
namespace ravenemu::n64 {

void Cpu::branch(std::uint32_t op, bool taken) noexcept {
    // L'instruction qui suit un branchement s'exécute toujours, pris ou non.
    delay_slot_ = true;
    if (!taken) return;
    next_pc_ = current_pc_ + 4U + (immediate(op) << 2U);
    if (next_pc_ == current_pc_) skip_waiting_loop();
}

void Cpu::branch_likely(std::uint32_t op, bool taken) noexcept {
    if (taken) {
        branch(op, true);
        return;
    }
    // Non pris, un branchement « likely » saute aussi l'instruction suivante.
    pc_ = next_pc_;
    next_pc_ = pc_ + 4U;
}

void Cpu::jump_to(std::uint64_t target) noexcept {
    delay_slot_ = true;
    next_pc_ = target;
    if (target == current_pc_) skip_waiting_loop();
}

// Un branchement sur lui-même suivi d'un NOP : le jeu n'a plus rien à faire et
// attend une interruption. Rien ne change d'un tour à l'autre que le temps, et
// seule une date de l'ordonnanceur peut l'en sortir : autant y aller d'un coup,
// par tours entiers, pour y arriver au même endroit de la boucle.
void Cpu::skip_waiting_loop() noexcept {
    constexpr Cycles turn = 2U * SystemControl::instruction_cycles;
    // Dans la même page que le branchement, le NOP se lit comme lui sans échec.
    const bool same_page = (pc_ & 0xFFFU) != 0 && (pc_ & 3U) == 0;
    std::uint32_t physical = 0;
    if (scheduler_.now >= scheduler_.next() || !same_page || !translate(pc_, Access::fetch, physical)) return;
    if (physical >= rdram_.size() || rdram_.read<std::uint32_t>(physical) != 0) return;
    scheduler_.now += (scheduler_.next() - scheduler_.now) / turn * turn;
}

void Cpu::execute(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto signed_a = static_cast<std::int64_t>(a);
    switch (op >> 26U) {
    case 0x00: execute_special(op); break;
    case 0x01: execute_register_immediate(op); break;
    case 0x03: set_reg(31, pc_ + 4U); [[fallthrough]];
    case 0x02: jump_to(((current_pc_ + 4U) & ~std::uint64_t{0x0FFFFFFF}) | ((op & 0x03FFFFFFU) << 2U)); break;
    case 0x04: branch(op, a == b); break;
    case 0x05: branch(op, a != b); break;
    case 0x06: branch(op, signed_a <= 0); break;
    case 0x07: branch(op, signed_a > 0); break;
    case 0x08: add_checked(rt(op), a, immediate(op)); break;
    case 0x09: set_reg(rt(op), extend(static_cast<std::uint32_t>(a + immediate(op)))); break;
    case 0x0A: set_reg(rt(op), signed_a < static_cast<std::int64_t>(immediate(op)) ? 1U : 0U); break;
    case 0x0B: set_reg(rt(op), a < immediate(op) ? 1U : 0U); break;
    case 0x0C: set_reg(rt(op), a & (op & 0xFFFFU)); break;
    case 0x0D: set_reg(rt(op), a | (op & 0xFFFFU)); break;
    case 0x0E: set_reg(rt(op), a ^ (op & 0xFFFFU)); break;
    case 0x0F: set_reg(rt(op), extend(op << 16U)); break;
    case 0x10: execute_system(op); break;
    case 0x11: execute_float(op); break;
    case 0x12: execute_unused_coprocessor(op); break;
    case 0x14: branch_likely(op, a == b); break;
    case 0x15: branch_likely(op, a != b); break;
    case 0x16: branch_likely(op, signed_a <= 0); break;
    case 0x17: branch_likely(op, signed_a > 0); break;
    case 0x18:
    case 0x19: execute_wide(op); break;
    default: execute_memory(op); break;
    }
}

// DADDI et DADDIU.
void Cpu::execute_wide(std::uint32_t op) noexcept {
    if (!system_.wide_instructions()) return raise(Exception::reserved_instruction);
    const auto a = registers_[rs(op)];
    if ((op >> 26U) == 0x18) add_checked_wide(rt(op), a, immediate(op));
    else set_reg(rt(op), a + immediate(op));
}

void Cpu::execute_special(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto low_b = static_cast<std::uint32_t>(b);
    const auto signed_a = static_cast<std::int64_t>(a);
    const auto signed_b = static_cast<std::int64_t>(b);
    const auto target = rd(op);
    switch (op & 0x3FU) {
    case 0x00: set_reg(target, extend(low_b << shift(op))); break;
    case 0x02: set_reg(target, extend(low_b >> shift(op))); break;
    // SRA décale les 64 bits du registre : les bits hauts entrent dans le résultat.
    case 0x03: set_reg(target, extend(static_cast<std::uint32_t>(signed_b >> shift(op)))); break;
    case 0x04: set_reg(target, extend(low_b << (a & 31U))); break;
    case 0x06: set_reg(target, extend(low_b >> (a & 31U))); break;
    case 0x07: set_reg(target, extend(static_cast<std::uint32_t>(signed_b >> (a & 31U)))); break;
    case 0x09: {
        const auto link = pc_ + 4U;
        jump_to(a);
        set_reg(target, link);
        break;
    }
    case 0x08: jump_to(a); break;
    case 0x0C: raise(Exception::system_call); break;
    case 0x0D: raise(Exception::breakpoint); break;
    case 0x0F: break; // SYNC : les accès sont déjà dans l'ordre
    case 0x10: set_reg(target, high_); break;
    case 0x11: high_ = a; break;
    case 0x12: set_reg(target, low_); break;
    case 0x13: low_ = a; break;
    case 0x18:
    case 0x19: multiply(op); break;
    case 0x1A:
    case 0x1B: divide(op); break;
    case 0x20: add_checked(target, a, b); break;
    case 0x21: set_reg(target, extend(static_cast<std::uint32_t>(a + b))); break;
    case 0x22: subtract_checked(target, a, b); break;
    case 0x23: set_reg(target, extend(static_cast<std::uint32_t>(a - b))); break;
    case 0x24: set_reg(target, a & b); break;
    case 0x25: set_reg(target, a | b); break;
    case 0x26: set_reg(target, a ^ b); break;
    case 0x27: set_reg(target, ~(a | b)); break;
    case 0x2A: set_reg(target, signed_a < signed_b ? 1U : 0U); break;
    case 0x2B: set_reg(target, a < b ? 1U : 0U); break;
    case 0x30: trap_if(signed_a >= signed_b); break;
    case 0x31: trap_if(a >= b); break;
    case 0x32: trap_if(signed_a < signed_b); break;
    case 0x33: trap_if(a < b); break;
    case 0x34: trap_if(a == b); break;
    case 0x36: trap_if(a != b); break;
    default: execute_special_wide(op); break;
    }
}

// Les instructions de 64 bits du même groupe : refusées hors du noyau tant que
// les adresses de 64 bits ne sont pas permises.
void Cpu::execute_special_wide(std::uint32_t op) noexcept {
    if (!system_.wide_instructions()) return raise(Exception::reserved_instruction);
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto signed_b = static_cast<std::int64_t>(b);
    const auto target = rd(op);
    switch (op & 0x3FU) {
    case 0x14: set_reg(target, b << (a & 63U)); break;
    case 0x16: set_reg(target, b >> (a & 63U)); break;
    case 0x17: set_reg(target, static_cast<std::uint64_t>(signed_b >> (a & 63U))); break;
    case 0x1C:
    case 0x1D: multiply_wide(op); break;
    case 0x1E:
    case 0x1F: divide_wide(op); break;
    case 0x2C: add_checked_wide(target, a, b); break;
    case 0x2D: set_reg(target, a + b); break;
    case 0x2E: subtract_checked_wide(target, a, b); break;
    case 0x2F: set_reg(target, a - b); break;
    case 0x38: set_reg(target, b << shift(op)); break;
    case 0x3A: set_reg(target, b >> shift(op)); break;
    case 0x3B: set_reg(target, static_cast<std::uint64_t>(signed_b >> shift(op))); break;
    case 0x3C: set_reg(target, b << (shift(op) + 32U)); break;
    case 0x3E: set_reg(target, b >> (shift(op) + 32U)); break;
    case 0x3F: set_reg(target, static_cast<std::uint64_t>(signed_b >> (shift(op) + 32U))); break;
    default: raise(Exception::reserved_instruction); break;
    }
}

void Cpu::execute_register_immediate(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto signed_a = static_cast<std::int64_t>(a);
    const auto value = immediate(op);
    const auto signed_value = static_cast<std::int64_t>(value);
    switch (rt(op)) {
    case 0x00: branch(op, signed_a < 0); break;
    case 0x01: branch(op, signed_a >= 0); break;
    case 0x02: branch_likely(op, signed_a < 0); break;
    case 0x03: branch_likely(op, signed_a >= 0); break;
    case 0x08: trap_if(signed_a >= signed_value); break;
    case 0x09: trap_if(a >= value); break;
    case 0x0A: trap_if(signed_a < signed_value); break;
    case 0x0B: trap_if(a < value); break;
    case 0x0C: trap_if(a == value); break;
    case 0x0E: trap_if(a != value); break;
    // Les formes « and link » notent l'adresse de retour même sans sauter.
    case 0x10: set_reg(31, pc_ + 4U); branch(op, signed_a < 0); break;
    case 0x11: set_reg(31, pc_ + 4U); branch(op, signed_a >= 0); break;
    case 0x12: set_reg(31, pc_ + 4U); branch_likely(op, signed_a < 0); break;
    case 0x13: set_reg(31, pc_ + 4U); branch_likely(op, signed_a >= 0); break;
    default: raise(Exception::reserved_instruction); break;
    }
}

bool Cpu::fetch(std::uint32_t& instruction) noexcept {
    if ((pc_ & 3U) != 0) [[unlikely]] {
        raise_address(Exception::address_load, pc_, false, false);
        return false;
    }
    std::uint32_t physical = 0;
    if (!translate(pc_, Access::fetch, physical)) return false;
    instruction = bus_.read<std::uint32_t>(physical);
    return true;
}

void Cpu::run() noexcept {
    while (scheduler_.now < scheduler_.next()) step();
}

void Cpu::step() noexcept {
    current_pc_ = pc_;
    current_delay_slot_ = delay_slot_;
    scheduler_.now += SystemControl::instruction_cycles;
    if (system_.interrupt_ready()) [[unlikely]] {
        raise(Exception::interrupt);
        return;
    }
    std::uint32_t instruction = 0;
    if (!fetch(instruction)) [[unlikely]] return;
    pc_ = next_pc_;
    next_pc_ += 4U;
    delay_slot_ = false;
    execute(instruction);
}

} // namespace ravenemu::n64
