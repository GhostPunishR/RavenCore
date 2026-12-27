#include "cpu/instructions.hpp"

#include <utility>

// Boucle d'exécution du VR4300.
namespace ravenemu::n64 {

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

template <std::size_t... index>
constexpr std::array<Cpu::Instruction, instruction_count> Cpu::make_instructions(std::index_sequence<index...>) noexcept {
    return {[](Cpu& cpu, std::uint32_t op) noexcept { cpu.instruction<index>(op); }...};
}

void Cpu::execute(std::uint32_t op) noexcept {
    static constexpr auto instructions = make_instructions(std::make_index_sequence<instruction_count>{});
    instructions[instruction_index(op)](*this, op);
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
    while (scheduler_.now < scheduler_.next()) {
        if (run_quickly()) step();
    }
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
