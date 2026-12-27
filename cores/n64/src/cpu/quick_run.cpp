#include "cpu/instructions.hpp"

#include <algorithm>

// La boucle courte du VR4300. Elle exécute à la suite les instructions d'une
// même page de RDRAM qui ne peuvent pas échouer, sans tenir à jour à chacune le
// compteur du programme, l'heure ni les interruptions : rien, entre deux dates
// de l'ordonnanceur, ne peut les changer. Dès qu'une instruction sort de
// l'ordinaire (registre d'un circuit, adresse refusée, instruction du
// système), elle rend la main à step(), qui fait tout. Le résultat est donc
// exactement celui de step() seul.
namespace ravenemu::n64 {

// Vrai si l'accès aligné à cette adresse arrive en RDRAM sans échec possible.
inline bool Cpu::reaches_memory(std::uint64_t address, unsigned size, bool writing, std::uint32_t& physical) const noexcept {
    if ((address & (size - 1U)) != 0) return false;
    const std::uint64_t offset = address - 0xFFFFFFFF80000000ULL;
    physical = static_cast<std::uint32_t>(offset) & 0x1FFFFFFFU;
    if (offset >= 0x40000000U && !find_recent_page(address, writing, physical)) [[unlikely]] return false;
    return physical < rdram_.size();
}

// Vrai si ce branchement mène à lui-même : step() sait sauter l'attente.
template <unsigned index>
bool Cpu::leads_to_itself(std::uint32_t op, std::uint64_t pc) const noexcept {
    if constexpr (index == special(0x08) || index == special(0x09)) return registers_[rs(op)] == pc;
    else if constexpr (index == 0x02 || index == 0x03) return (op & 0x03FFFFFFU) == ((pc >> 2U) & 0x03FFFFFFU);
    else return (op & 0xFFFFU) == 0xFFFFU;
}

template <unsigned index>
Cpu::Outcome Cpu::quick_instruction(std::uint32_t op, std::uint64_t pc) noexcept {
    constexpr auto kind = instruction_kind(index);
    if constexpr (kind == InstructionKind::floating || kind == InstructionKind::float_memory || kind == InstructionKind::float_branch) {
        if (!system_.coprocessor_usable(1)) return Outcome::refused;
    }
    if constexpr (kind == InstructionKind::computation || kind == InstructionKind::wide_computation) {
        compute<index>(op); // le noyau a droit aux 64 bits
        return Outcome::done;
    } else if constexpr (kind == InstructionKind::memory || kind == InstructionKind::wide_memory || kind == InstructionKind::float_memory) {
        using Access = MemoryAccess<index>;
        using Value = typename Access::Value;
        std::uint32_t physical = 0;
        if (!reaches_memory(registers_[rs(op)] + immediate(op), sizeof(Value), Access::writing, physical)) return Outcome::refused;
        if constexpr (Access::writing) rdram_.write<Value>(physical, static_cast<Value>(value_to_store<index>(op)));
        else receive<index>(op, rdram_.read<Value>(physical));
        return Outcome::done;
    } else if constexpr (kind == InstructionKind::branch || kind == InstructionKind::float_branch) {
        if (delay_slot_ || leads_to_itself<index>(op, pc)) return Outcome::refused;
        current_pc_ = pc;
        pc_ = pc + 4U;
        next_pc_ = pc + 8U;
        take_branch<index>(op);
        return Outcome::branched;
    } else if constexpr (kind == InstructionKind::floating) {
        if (execute_float<index>(op)) return Outcome::done;
        current_pc_ = pc;
        current_delay_slot_ = delay_slot_;
        raise(Exception::floating_point);
        return Outcome::raised;
    } else {
        return Outcome::refused;
    }
}

template <unsigned first, std::size_t... offset>
constexpr std::array<Cpu::QuickInstruction, sizeof...(offset)> Cpu::make_quick_group(std::index_sequence<offset...>) noexcept {
    return {[](Cpu& cpu, std::uint32_t op, std::uint64_t pc) noexcept { return cpu.quick_instruction<first + offset>(op, pc); }...};
}

// La même chose par code : trois d'entre eux en regroupent d'autres.
template <unsigned code>
Cpu::Outcome Cpu::quick_code(Cpu& cpu, std::uint32_t op, std::uint64_t pc) noexcept {
    if constexpr (code == 0x00) {
        static constexpr auto group = make_quick_group<special(0)>(std::make_index_sequence<64>{});
        return group[op & 63U](cpu, op, pc);
    } else if constexpr (code == 0x01) {
        static constexpr auto group = make_quick_group<register_immediate(0)>(std::make_index_sequence<32>{});
        return group[rt(op)](cpu, op, pc);
    } else if constexpr (code == 0x11) {
        static constexpr auto group = make_quick_group<float_format(0)>(std::make_index_sequence<32>{});
        return group[rs(op)](cpu, op, pc);
    } else {
        return cpu.quick_instruction<code>(op, pc);
    }
}

template <std::size_t... code>
constexpr std::array<Cpu::QuickInstruction, 64> Cpu::make_quick_codes(std::index_sequence<code...>) noexcept { return {&Cpu::quick_code<code>...}; }

// Rend vrai si la prochaine instruction revient à step().
bool Cpu::run_quickly() noexcept {
    static constexpr auto codes = make_quick_codes(std::make_index_sequence<64>{});
    constexpr std::uint64_t page_size = 0x1000;
    if (delay_slot_ || system_.interrupt_ready() || system_.mode() != Mode::kernel) return true;
    std::uint32_t physical = 0;
    if (!reaches_memory(pc_, sizeof(std::uint32_t), false, physical) || rdram_.claims().is_page_drawn(physical)) return true;

    const std::uint64_t page = pc_ & ~(page_size - 1U);
    const std::uint8_t* const code = rdram_.cells().bytes().data() + (physical & ~std::uint32_t{page_size - 1U});
    const auto execute_at = [this, code](std::uint64_t pc) {
        const auto op = load_big_endian<std::uint32_t>(code + (pc & (page_size - 1U)));
        return codes[op >> 26U](*this, op, pc);
    };

    // Instructions que l'on peut commencer avant la prochaine date.
    std::uint64_t left = std::min<std::uint64_t>((scheduler_.next() - scheduler_.now + SystemControl::instruction_cycles - 1U) / SystemControl::instruction_cycles, 1U << 20U);
    const auto leave = [&, first = left](bool step_next) {
        scheduler_.now += (first - left) * SystemControl::instruction_cycles;
        return step_next;
    };
    const auto leave_at = [&](std::uint64_t pc, bool step_next) {
        pc_ = pc;
        next_pc_ = pc + 4U;
        return leave(step_next);
    };

    std::uint64_t pc = pc_;
    for (;;) {
        const std::uint64_t start = pc;
        const std::uint64_t end = std::min(page + page_size, pc + left * 4U);
        auto outcome = Outcome::done;
        while (pc != end && (outcome = execute_at(pc)) == Outcome::done) pc += 4U;
        left -= (pc - start) / 4U;
        if (outcome == Outcome::done) {
            current_pc_ = pc - 4U;
            current_delay_slot_ = false;
            return leave_at(pc, false);
        }
        if (outcome == Outcome::refused) return leave_at(pc, true);
        --left;
        if (outcome == Outcome::raised) return leave(false);

        // Un branchement : l'instruction qui le suit, puis là où il mène.
        current_delay_slot_ = false;
        if (delay_slot_) {
            pc += 4U;
            if (left == 0 || pc == page + page_size) return leave(false);
            outcome = execute_at(pc);
            if (outcome == Outcome::refused) return leave(true);
            --left;
            if (outcome == Outcome::raised) return leave(false);
            delay_slot_ = false;
            current_pc_ = pc;
            current_delay_slot_ = true;
            pc = next_pc_;
        } else {
            pc = pc_; // non pris, il a sauté l'instruction suivante
        }
        if (left == 0 || pc - page >= page_size || (pc & 3U) != 0) return leave_at(pc, false);
    }
}

} // namespace ravenemu::n64
