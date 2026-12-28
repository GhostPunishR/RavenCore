#include "cpu/recompiler/block_compiler.hpp"

#include "cpu/recompiler/host_registers.hpp"
#include "kernel/process_memory.hpp"

namespace ravenemu::n3ds::recompiler {

using arm::ArmOp;

bool BlockCompiler::compile(std::uint32_t key, std::size_t origin) {
    code_.clear();
    exits_.clear();
    links_.clear();
    floats_.forget_all();
    origin_ = origin;
    executed_ = 0;
    total_ = 0;
    in_region_ = false;
    if (!scan(key)) return false;
    find_live_flags();

    const auto charge = code_.here();
    code_.subtract_value(host::remaining, host::remaining, 0);
    const auto late = code_.jump_if_bit_set(host::remaining, 31);
    if (!translate_all()) {
        total_ = executed_;
        emit_exit({Exit::Kind::interpret, executed_, current_->address | (current_->thumb ? 1U : 0U), floats_.pending(), {}});
    }
    code_.complete_value(charge, total_);
    for (const auto& exit : exits_) {
        for (const auto jump : exit.from) code_.aim_here(jump);
        emit_exit(exit);
    }
    code_.aim_here(late);
    if (total_ != 0) code_.add_value(host::remaining, host::remaining, total_);
    code_.set(host::target, key);
    jump_out(stubs_.out_of_time);
    for (const auto& [place, target] : links_) {
        code_.aim_here(place);
        code_.set(host::target, target);
        jump_out(stubs_.lookup);
    }
    return true;
}

bool BlockCompiler::scan(std::uint32_t key) {
    block_.clear();
    const auto thumb = (key & 1U) != 0;
    auto address = key & ~1U;
    auto& space = memory_.space();
    while (block_.size() < longest && memory_.fixed_code(address)) {
        if (thumb) {
            const auto following = memory_.fixed_code(address + 2U) ? space.fetch<std::uint16_t>(address + 2U) : std::uint16_t{0};
            block_.push_back(decode_thumb(address, space.fetch<std::uint16_t>(address), following));
        } else {
            block_.push_back(decode_arm(address, space.fetch<std::uint32_t>(address)));
        }
        const auto& last = block_.back();
        address += last.size;
        if (last.leaves && last.condition == always) break;
    }
    return !block_.empty();
}

// À la fin du bloc, tout peut encore servir ; en remontant, une instruction qui
// remplace un drapeau rend inutile ce qu'il valait avant elle.
void BlockCompiler::find_live_flags() noexcept {
    auto live = flag::all;
    for (auto entry = block_.rbegin(); entry != block_.rend(); ++entry) {
        entry->live = live;
        live = (live & ~entry->writes) | entry->reads;
    }
}

// Rend faux si le bloc s'arrête devant `current_`, laissée à l'interpréteur.
bool BlockCompiler::translate_all() {
    const Instruction* previous = nullptr;
    for (const auto& instruction : block_) {
        if (in_region_ && (instruction.condition != previous->condition || previous->changes_flags || previous->leaves ||
                           is_float(instruction) != is_float(*previous)))
            close_region();
        current_ = &instruction;
        has_cold_exit_ = false;
        auto done = Done::unsupported;
        if (instruction.kind == Instruction::Kind::branch && instruction.condition != always && !instruction.link && !in_region_) {
            exits_.push_back({Exit::Kind::link, executed_ + instruction.count, instruction.target, floats_.pending(),
                              {code_.jump_if(instruction.condition)}});
            done = Done::next;
        } else if (instruction.kind != Instruction::Kind::unknown) {
            if (instruction.condition != always && !in_region_) open_region(instruction);
            done = translate(instruction);
        }
        if (done == Done::unsupported) {
            if (in_region_) close_region();
            return false;
        }
        executed_ += instruction.count;
        if (done == Done::left && !in_region_) return true;
        previous = &instruction;
    }
    if (in_region_) close_region();
    total_ = executed_;
    emit_exit({Exit::Kind::link, executed_, current_->next(), floats_.pending(), {}});
    return true;
}

// Les instructions de suite qui ont la même condition partagent un saut. Celles
// qui calculent en flottant ont le leur : à sa fin, on ne sait plus si les
// registres gardés sont à jour, et ils repartent de la mémoire.
void BlockCompiler::open_region(const Instruction& instruction) {
    if (is_float(instruction)) floats_.write_back_all();
    region_ = code_.jump_if(instruction.condition ^ 1U);
    in_region_ = true;
}

void BlockCompiler::close_region() {
    if (is_float(*current_)) {
        floats_.write_back_all();
        floats_.forget_all();
    }
    code_.aim_here(region_);
    in_region_ = false;
}

BlockCompiler::Done BlockCompiler::translate(const Instruction& instruction) {
    switch (instruction.kind) {
    case Instruction::Kind::branch: return translate_branch(instruction);
    case Instruction::Kind::constant: code_.set(instruction.opcode, instruction.target); return Done::next;
    default: return translate_arm(instruction);
    }
}

BlockCompiler::Done BlockCompiler::translate_arm(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto operation = operation_of(opcode);
    const auto rd = (opcode >> 12U) & 15U;
    switch (operation) {
    case ArmOp::data_immediate:
    case ArmOp::data_shift_immediate:
    case ArmOp::data_shift_register: return translate_data(instruction, operation);
    case ArmOp::branch_exchange: return branch_to(source(instruction, opcode & 15U, host::scratch), true, instruction.thumb);
    case ArmOp::branch_link_exchange:
        code_.move(host::target, source(instruction, opcode & 15U, host::target));
        code_.set(host::link, instruction.next());
        return branch_to(host::target, true, instruction.thumb);
    case ArmOp::single_transfer_immediate:
    case ArmOp::single_transfer_register:
    case ArmOp::halfword_transfer:
    case ArmOp::block_transfer:
    case ArmOp::exclusive: return translate_memory(instruction, operation);
    case ArmOp::float_instruction: return is_float(instruction) ? translate_float(instruction) : Done::unsupported;
    case ArmOp::coprocessor_register:
        if (is_float(instruction)) return translate_float(instruction);
        // CP15 : mémoire locale du fil, et barrières sans effet ici.
        if (((opcode >> 8U) & 15U) != 15 || rd == 15) return Done::unsupported;
        if ((opcode & 0x0010'0000U) == 0) return ((opcode >> 16U) & 15U) == 7 ? Done::next : Done::unsupported;
        if ((opcode & 0x000f'00efU) != 0x000d'0060U) return Done::unsupported;
        code_.load(Width::word, rd, host::state, layout_.local_storage);
        return Done::next;
    default: return translate_media(instruction, operation);
    }
}

BlockCompiler::Done BlockCompiler::translate_branch(const Instruction& instruction) {
    if (instruction.link) code_.set(host::link, instruction.next());
    leave(Exit::Kind::link, instruction.target);
    return Done::left;
}

BlockCompiler::Done BlockCompiler::branch_to(Host value, bool exchange, bool thumb) {
    if (exchange) code_.move(host::target, value);
    else if (thumb) code_.logic_value(Logic::bit_or, host::target, value, *logical_immediate(1U));
    else code_.logic_value(Logic::bit_and, host::target, value, *logical_immediate(~3U));
    leave(Exit::Kind::indirect, 0);
    return Done::left;
}

// Sans condition, l'instruction finit le bloc et sa sortie est écrite sur place.
// Sinon le bloc continue : sa sortie est écrite à la fin.
void BlockCompiler::leave(Exit::Kind kind, std::uint32_t target) {
    Exit exit{kind, executed_ + current_->count, target, floats_.pending(), {}};
    if (in_region_) {
        exit.from.push_back(code_.jump());
        exits_.push_back(std::move(exit));
    } else {
        total_ = exit.executed;
        emit_exit(exit);
    }
}

// Sortie de l'instruction en cours avant qu'elle ait rien changé : l'interpréteur
// la refait en entier.
BlockCompiler::Exit& BlockCompiler::cold_exit() {
    if (!has_cold_exit_) {
        exits_.push_back({Exit::Kind::interpret, executed_, current_->address | (current_->thumb ? 1U : 0U), floats_.pending(), {}});
        has_cold_exit_ = true;
    }
    return exits_.back();
}

void BlockCompiler::emit_exit(const Exit& exit) {
    floats_.emit(exit.floats);
    if (exit.executed != total_) code_.add_value(host::remaining, host::remaining, total_ - exit.executed);
    switch (exit.kind) {
    case Exit::Kind::link: links_.push_back({code_.jump(), exit.target}); break;
    case Exit::Kind::indirect: jump_out(stubs_.indirect); break;
    default:
        code_.set(host::target, exit.target);
        jump_out(stubs_.interpret);
        break;
    }
}

void BlockCompiler::jump_out(std::size_t stub) {
    const auto place = code_.jump();
    code_.aim(place, stub - origin_);
}

bool BlockCompiler::is_float(const Instruction& instruction) noexcept {
    const auto opcode = instruction.opcode;
    return instruction.kind == Instruction::Kind::arm && ((opcode >> 9U) & 7U) == 5U && ((opcode >> 26U) & 3U) == 3U &&
           ((opcode >> 24U) & 15U) != 15U;
}

} // namespace ravenemu::n3ds::recompiler
