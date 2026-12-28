#include "cpu/recompiler/block_compiler.hpp"
#include "cpu/recompiler/host_registers.hpp"
#include "kernel/process_memory.hpp"

// Unité flottante. L'ARM64 suit les mêmes règles que la VFP : arrondis, NaN,
// dénormalisés ramenés à zéro et drapeaux cumulés, choisis par les mêmes bits de
// contrôle. Les vecteurs courts de la VFP restent à l'interpréteur (Processor).
namespace ravenemu::n3ds::recompiler {

namespace {

constexpr std::uint32_t move_status = 0x0ef1'fa10U;  // FMSTAT
// Registres de travail ; V16 à V31 gardent ceux du programme (FloatCache).
constexpr Host result = 0;
constexpr Host product = 1;
constexpr Host negated = 2;
constexpr Host first_double = 3;
constexpr Host second_double = 4;
constexpr Host third_double = 5;
// Au-delà, une suite de registres passe directement d'une mémoire à l'autre.
constexpr unsigned longest_cached = 8;

constexpr unsigned register_at(std::uint32_t opcode, unsigned bit) noexcept { return (opcode >> bit) & 15U; }
constexpr bool bit_at(std::uint32_t opcode, unsigned bit) noexcept { return ((opcode >> bit) & 1U) != 0; }
// Un numéro de registre : simple, quatre bits puis le bit bas ; double, quatre bits.
constexpr unsigned float_index(std::uint32_t opcode, unsigned field, unsigned low, bool wide) noexcept {
    const auto number = register_at(opcode, field);
    return wide ? number : (number << 1U) | ((opcode >> low) & 1U);
}

} // namespace

Host BlockCompiler::read_float(unsigned index, bool wide, Host temporary) {
    if (!wide) return floats_.read(index);
    floats_.write_back(index * 2U, 2);
    code_.load_float(temporary, host::state, layout_.floats + index * 8U, true);
    return temporary;
}

Host BlockCompiler::float_destination(unsigned index, bool wide) { return wide ? result : floats_.define(index); }

void BlockCompiler::finish_float(unsigned index, bool wide) {
    if (!wide) return;
    code_.store_float(result, host::state, layout_.floats + index * 8U, true);
    floats_.forget(index * 2U, 2);
}

BlockCompiler::Done BlockCompiler::translate_float(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    if (((opcode >> 25U) & 7U) == 7U) return bit_at(opcode, 4) ? float_move(opcode) : float_compute(opcode);
    if (((opcode >> 21U) & 15U) == 2U) return float_move_pair(opcode);
    return float_transfer(opcode);
}

BlockCompiler::Done BlockCompiler::float_compute(std::uint32_t opcode) {
    const auto wide = bit_at(opcode, 8);
    const auto operation = ((opcode >> 20U) & 8U) | ((opcode >> 19U) & 6U) | ((opcode >> 6U) & 1U);
    const auto one_operand = operation == 15 && ((opcode >> 17U) & 7U) == 0;
    if (operation == 15 && !one_operand) return float_extension(opcode);
    if (operation > 8 && !one_operand) return Done::unsupported;
    const auto target = float_index(opcode, 12, 22, wide);
    const auto right = read_float(float_index(opcode, 0, 5, wide), wide, first_double);
    if (one_operand) {
        const auto kind = static_cast<FloatMove>(((opcode >> 15U) & 2U) | ((opcode >> 7U) & 1U));
        code_.compute(kind, float_destination(target, wide), right, wide);
    } else {
        const auto left = read_float(float_index(opcode, 16, 7, wide), wide, second_double);
        const auto previous = operation < 4 ? read_float(target, wide, third_double) : zero;
        float_arithmetic(operation, float_destination(target, wide), previous, left, right, wide);
    }
    finish_float(target, wide);
    return Done::next;
}

// FMAC et ses variantes arrondissent le produit avant l'addition : ce n'est pas
// l'opération fusionnée de l'ARM64.
void BlockCompiler::float_arithmetic(std::uint32_t operation, Host destination, Host previous, Host left, Host right, bool wide) {
    if (operation < 4) {
        code_.compute((operation & 1U) != 0 ? FloatOp::negated_multiply : FloatOp::multiply, product, left, right, wide);
        if (operation >= 2) {
            code_.compute(FloatMove::negate, negated, previous, wide);
            previous = negated;
        }
        code_.compute(FloatOp::add, destination, previous, product, wide);
        return;
    }
    constexpr FloatOp operations[]{FloatOp::multiply, FloatOp::negated_multiply, FloatOp::add, FloatOp::subtract, FloatOp::divide};
    code_.compute(operations[operation - 4U], destination, left, right, wide);
}

// Comparaisons et conversions. Un entier est rangé dans un registre simple. Celles
// qui arrondissent selon le mode choisi restent à l'interpréteur.
BlockCompiler::Done BlockCompiler::float_extension(std::uint32_t opcode) {
    const auto wide = bit_at(opcode, 8);
    const auto operation = ((opcode >> 15U) & 0x1eU) | ((opcode >> 7U) & 1U);
    const auto target = float_index(opcode, 12, 22, wide);
    const auto source = float_index(opcode, 0, 5, wide);
    switch (operation) {
    case 0x08:
    case 0x09:
    case 0x0a:
    case 0x0b: float_compare(opcode); return Done::next;
    case 0x0f: {
        const auto value = read_float(source, wide, first_double);
        const auto converted = float_index(opcode, 12, 22, !wide);
        const auto destination = float_destination(converted, !wide);
        if (wide) code_.narrow(destination, value);
        else code_.widen(destination, value);
        finish_float(converted, !wide);
        return Done::next;
    }
    case 0x10:
    case 0x11:
        code_.float_to_register(host::scratch, floats_.read(float_index(opcode, 0, 5, false)));
        code_.from_integer(float_destination(target, wide), host::scratch, (operation & 1U) != 0, wide);
        finish_float(target, wide);
        return Done::next;
    case 0x19:
    case 0x1b:
        code_.to_integer(host::scratch, read_float(source, wide, first_double), (operation & 2U) != 0, wide);
        code_.register_to_float(floats_.define(float_index(opcode, 12, 22, false)), host::scratch);
        return Done::next;
    default: return Done::unsupported;
    }
}

// Le résultat va dans le FPSCR. Presque toujours, le FMSTAT qui suit le copie
// dans les drapeaux du processeur : la comparaison de l'hôte les y a déjà mis.
void BlockCompiler::float_compare(std::uint32_t opcode) {
    const auto wide = bit_at(opcode, 8);
    const auto strict = bit_at(opcode, 7);
    const auto left = read_float(float_index(opcode, 12, 22, wide), wide, first_double);
    const auto* following = current_ + 1;
    status_moved_ = current_ != &block_.back() && following->kind == Instruction::Kind::arm &&
                    following->condition == current_->condition && (following->opcode & 0x0fff'ffffU) == move_status;
    const auto preserves = !status_moved_ && live(flag::all);
    if (preserves) code_.read_flags(host::flags);
    if (bit_at(opcode, 16)) code_.compare_zero(left, strict, wide);
    else code_.compare(left, read_float(float_index(opcode, 0, 5, wide), wide, second_double), strict, wide);
    code_.read_flags(host::scratch);
    if (preserves) code_.write_flags(host::flags);
    code_.shift(host::scratch, host::scratch, Shift::lsr, 28);
    code_.load(Width::word, host::value, host::state, layout_.float_control);
    code_.insert(host::value, host::scratch, 28, 4);
    code_.store(Width::word, host::value, host::state, layout_.float_control);
}

void BlockCompiler::float_status() {
    if (!status_moved_) {
        code_.load(Width::word, host::scratch, host::state, layout_.float_control);
        code_.logic_value(Logic::bit_and, host::scratch, host::scratch, *logical_immediate(0xf000'0000U));
        code_.write_flags(host::scratch);
    }
    status_moved_ = false;
}

// FMSR, FMRS, FMDLR, FMDHR, FMRDL, FMRDH et FMSTAT.
BlockCompiler::Done BlockCompiler::float_move(std::uint32_t opcode) {
    if ((opcode & 0x0fff'ffffU) == move_status) {
        float_status();
        return Done::next;
    }
    const auto operation = (opcode >> 21U) & 7U;
    const auto rd = register_at(opcode, 12);
    const auto wide = bit_at(opcode, 8);
    if (rd == 15 || operation >= (wide ? 2U : 1U)) return Done::unsupported;
    const auto index = register_at(opcode, 16) * 2U + (wide ? operation : (opcode >> 7U) & 1U);
    if (bit_at(opcode, 20)) code_.float_to_register(rd, floats_.read(index));
    else code_.register_to_float(floats_.define(index), rd);
    return Done::next;
}

// FMSRR, FMRRS, FMDRR et FMRRD.
BlockCompiler::Done BlockCompiler::float_move_pair(std::uint32_t opcode) {
    const auto low = register_at(opcode, 12);
    const auto high = register_at(opcode, 16);
    const auto first = float_index(opcode, 0, 5, false);
    if (!bit_at(opcode, 22) || (opcode & 0xd0U) != 0x10U || (bit_at(opcode, 8) && bit_at(opcode, 5)) || first == 31 || low == 15 ||
        high == 15)
        return Done::unsupported;
    if (bit_at(opcode, 20)) {
        code_.float_to_register(low, floats_.read(first));
        code_.float_to_register(high, floats_.read(first + 1U));
    } else {
        code_.register_to_float(floats_.define(first), low);
        code_.register_to_float(floats_.define(first + 1U), high);
    }
    return Done::next;
}

// FLDS, FLDD, FSTS, FSTD, FLDM et FSTM, avec les mêmes formes refusées que
// l'interpréteur (FloatUnit::transfer).
BlockCompiler::Done BlockCompiler::float_transfer(std::uint32_t opcode) {
    const auto pre = bit_at(opcode, 24);
    const auto up = bit_at(opcode, 23);
    const auto write_back = bit_at(opcode, 21);
    const auto wide = bit_at(opcode, 8);
    const auto load = bit_at(opcode, 20);
    const auto single = pre && !write_back;
    const auto rn = register_at(opcode, 16);
    if ((!single && pre == up) || (wide && bit_at(opcode, 22)) || (write_back && rn == 15)) return Done::unsupported;
    const auto offset = (opcode & 0xffU) * 4U;
    auto count = opcode & 0xffU;
    if (single) count = wide ? 2U : 1U;
    else if (wide) count &= ~1U;
    const auto first = float_index(opcode, 12, 22, false);
    if (count == 0 || first + count > FloatCache::register_count) return Done::unsupported;

    auto address = rn;
    if (rn == 15) {
        const auto place = !pre ? current_->pc() : up ? current_->pc() + offset : current_->pc() - offset;
        code_.set(host::target, place);
        address = host::target;
    } else if (pre && offset != 0) {
        displace(host::target, rn, offset, up);
        address = host::target;
    }
    if (!load) {
        if (count > longest_cached) floats_.write_back(first, count);
        else for (auto index = first; index < first + count; ++index) static_cast<void>(floats_.read(index));
    }
    find_words(address, load ? host::reads : host::writes, count);
    if (load) load_words(first, count);
    else store_words(first, count);
    if (write_back) displace(rn, rn, offset, up);
    return Done::next;
}

void BlockCompiler::load_words(unsigned first, unsigned count) {
    const auto cached = count <= longest_cached;
    for (unsigned done = 0; done < count; done += 2) {
        const auto place = done * 4U;
        const auto alone = done + 1 == count;
        const auto low = cached ? floats_.define(first + done) : result;
        const auto high = cached && !alone ? floats_.define(first + done + 1U) : product;
        if (alone) code_.load_float(low, host::scratch, place);
        else code_.load_float_pair(low, high, host::scratch, static_cast<int>(place));
        if (cached) continue;
        const auto home = layout_.floats + (first + done) * 4U;
        code_.store_float(low, host::state, home);
        if (!alone) code_.store_float(high, host::state, home + 4U);
    }
    if (!cached) floats_.forget(first, count);
}

void BlockCompiler::store_words(unsigned first, unsigned count) {
    const auto cached = count <= longest_cached;
    for (unsigned done = 0; done < count; done += 2) {
        const auto place = done * 4U;
        const auto alone = done + 1 == count;
        auto low = result;
        auto high = product;
        if (cached) {
            low = floats_.read(first + done);
            if (!alone) high = floats_.read(first + done + 1U);
        } else {
            const auto home = layout_.floats + (first + done) * 4U;
            code_.load_float(low, host::state, home);
            if (!alone) code_.load_float(high, host::state, home + 4U);
        }
        if (alone) code_.store_float(low, host::scratch, place);
        else code_.store_float_pair(low, high, host::scratch, static_cast<int>(place));
    }
}

} // namespace ravenemu::n3ds::recompiler
