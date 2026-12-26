#include "cpu/cpu.hpp"

// Instructions des coprocesseurs : le système (0), les flottants (1) et le
// coprocesseur 2, que la console n'a pas mais dont le VR4300 garde un registre.
namespace ravenemu::n64 {
namespace {

enum Transfer : unsigned { move_from = 0, move_wide_from = 1, control_from = 2, move_to = 4, move_wide_to = 5, control_to = 6, condition_branch = 8 };

} // namespace

bool Cpu::require_coprocessor(unsigned number) noexcept {
    if (system_.coprocessor_usable(number)) [[likely]] return true;
    raise(Exception::coprocessor_unusable, number);
    return false;
}

void Cpu::write_system(unsigned index, std::uint64_t value) noexcept {
    system_.write(index, value);
    if (index == SystemControl::status) floats_.set_full_registers(system_.full_floats());
}

void Cpu::execute_system(std::uint32_t op) noexcept {
    if (!require_coprocessor(0)) return;
    if ((op & 0x02000000U) != 0) {
        switch (op & 0x3FU) {
        case 0x01: system_.tlb_read(); break;
        case 0x02: system_.tlb_write(false); break;
        case 0x06: system_.tlb_write(true); break;
        case 0x08: system_.tlb_probe(); break;
        case 0x10: raise(Exception::reserved_instruction); break; // l'ancien RFE
        case 0x18:
            linked_ = false;
            jump(system_.leave());
            break;
        default: break; // les autres codes ne font rien
        }
        return;
    }
    switch (rs(op)) {
    case move_from: set_reg(rt(op), extend(static_cast<std::uint32_t>(system_.read(rd(op))))); break;
    case move_wide_from: set_reg(rt(op), system_.read(rd(op))); break;
    case move_to:
    case move_wide_to: write_system(rd(op), registers_[rt(op)]); break;
    case control_from:
    case control_to:
    case condition_branch: break; // reconnus, sans effet
    default: raise(Exception::reserved_instruction); break;
    }
}

void Cpu::execute_float(std::uint32_t op) noexcept {
    if (!require_coprocessor(1)) return;
    const auto target = rt(op);
    const auto source = rd(op);
    bool done = true;
    switch (rs(op)) {
    case move_from: set_reg(target, extend(floats_.read_word(source))); break;
    case move_wide_from: set_reg(target, floats_.read_double(source)); break;
    case control_from: set_reg(target, extend(floats_.read_control(source))); break;
    case move_to: floats_.write_word(source, static_cast<std::uint32_t>(registers_[target])); break;
    case move_wide_to: floats_.write_double(source, registers_[target]); break;
    case control_to: done = floats_.write_control(source, static_cast<std::uint32_t>(registers_[target])); break;
    case condition_branch: {
        const bool taken = floats_.condition_met() == ((target & 1U) != 0);
        (target & 2U) != 0 ? branch_likely(op, taken) : branch(op, taken);
        break;
    }
    default: done = floats_.execute(op); break;
    }
    if (!done) raise(Exception::floating_point);
}

void Cpu::execute_unused_coprocessor(std::uint32_t op) noexcept {
    if (!require_coprocessor(2)) return;
    switch (rs(op)) {
    case move_from:
    case control_from: set_reg(rt(op), extend(static_cast<std::uint32_t>(coprocessor2_))); break;
    case move_wide_from: set_reg(rt(op), coprocessor2_); break;
    case move_to:
    case move_wide_to:
    case control_to: coprocessor2_ = registers_[rt(op)]; break;
    default: raise(Exception::reserved_instruction, 2); break;
    }
}

} // namespace ravenemu::n64
