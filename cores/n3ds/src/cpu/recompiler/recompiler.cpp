#include "cpu/recompiler/recompiler.hpp"

#include "cpu/recompiler/host_registers.hpp"
#include "kernel/process_memory.hpp"

namespace ravenemu::n3ds::recompiler {
namespace {

// Bits du FPSCR communs avec les registres de l'hôte.
constexpr std::uint32_t control_bits = 0x03c0'0000U;  // NaN par défaut, dénormalisés à zéro, arrondi
constexpr std::uint32_t entry_bits = 12;              // de l'indice dans la table des blocs
constexpr int saved_bytes = 80;

// En ARM, une adresse mal alignée est ramenée au mot.
constexpr std::uint32_t aligned(std::uint32_t target) noexcept { return (target & 1U) != 0 ? target : target & ~3U; }

} // namespace

std::unique_ptr<Recompiler> Recompiler::create(const ProcessMemory& memory, const Layout& layout) {
    if (!CodeMemory::supported()) return nullptr;
    auto recompiler = std::make_unique<Recompiler>(memory, layout);
    return recompiler->broken_ ? nullptr : std::move(recompiler);
}

Recompiler::Recompiler(const ProcessMemory& memory, const Layout& layout)
    : memory_(memory), layout_(layout), code_(memory_words), compiler_(memory, layout_, stubs_) {
    static_assert(entry_count == std::size_t{1} << entry_bits && sizeof(Entry) == 16);
    broken_ = !code_.ready() || layout_.floats % 8U != 0;
    if (!broken_) write_stubs();
}

std::uint32_t Recompiler::code_version() const noexcept { return memory_.code_version(); }

// Entrée dans le code recompilé : les registres du programme passent de la mémoire
// à l'hôte. Rend la place de l'entrée.
std::size_t Recompiler::emit_entry(Assembler& code) const {
    const auto place = code.here();
    code.move_stack(-saved_bytes);
    for (Host saved = 19; saved < 27; saved += 2) code.store_pair_wide(saved, saved + 1U, stack, static_cast<int>(saved - 19U) * 8);
    code.read_float_control(host::carry);
    code.store(Width::wide, host::carry, stack, 64);
    code.move_wide(host::state, 0);
    code.move_wide(host::reads, 1);
    code.move_wide(host::writes, 2);
    code.move_wide(host::blocks, 3);
    code.move_wide(host::value, 4);
    code.move(host::remaining, 5);

    code.load(Width::word, host::scratch, host::state, layout_.float_control);
    code.logic_value(Logic::bit_and, host::scratch, host::scratch, *logical_immediate(control_bits));
    code.write_float_control(host::scratch);
    code.write_float_status(zero);
    code.load(Width::byte, host::scratch, host::state, layout_.overflow);
    code.shift(host::scratch, host::scratch, Shift::lsl, 28);
    unsigned bit = 29;
    for (const auto flag : {layout_.carry, layout_.zero, layout_.negative}) {
        code.load(Width::byte, host::scratch2, host::state, flag);
        code.insert(host::scratch, host::scratch2, bit++, 1);
    }
    code.write_flags(host::scratch);
    for (Host first = 0; first < 14; first += 2) code.load_pair(first, first + 1U, host::state, static_cast<int>(first * 4U));
    code.load(Width::word, host::link, host::state, host::link * 4U);
    code.jump_to(host::value);
    return place;
}

// Retour au C++ : host::target dit où reprendre, host::scratch2 pourquoi.
void Recompiler::emit_departure(Assembler& code) const {
    for (Host first = 0; first < 14; first += 2) code.store_pair(first, first + 1U, host::state, static_cast<int>(first * 4U));
    code.store(Width::word, host::link, host::state, host::link * 4U);
    code.read_flags(host::scratch);
    unsigned bit = 28;
    for (const auto flag : {layout_.overflow, layout_.carry, layout_.zero, layout_.negative}) {
        code.extract(host::value, host::scratch, bit++, 1);
        code.store(Width::byte, host::value, host::state, flag);
    }
    // Drapeaux flottants cumulés : bits 0 à 4, et 7.
    code.read_float_status(host::scratch);
    code.load(Width::word, host::flags, host::state, layout_.float_control);
    code.logic_value(Logic::bit_and, host::value, host::scratch, *logical_immediate(0x1fU));
    code.logic_value(Logic::bit_and, host::scratch, host::scratch, *logical_immediate(0x80U));
    code.logic(Logic::bit_or, host::flags, host::flags, host::value);
    code.logic(Logic::bit_or, host::flags, host::flags, host::scratch);
    code.store(Width::word, host::flags, host::state, layout_.float_control);
    code.load(Width::wide, host::scratch, stack, 64);
    code.write_float_control(host::scratch);

    code.move(0, host::target);
    code.move(1, host::remaining);
    code.or_wide(1, 1, host::scratch2, 32);
    for (Host saved = 19; saved < 27; saved += 2) code.load_pair_wide(saved, saved + 1U, stack, static_cast<int>(saved - 19U) * 8);
    code.move_stack(saved_bytes);
    code.leave();
}

void Recompiler::write_stubs() {
    Assembler code;
    static_cast<void>(emit_entry(code));  // au tout début

    // Saut calculé : le bloc est le plus souvent dans la table.
    stubs_.indirect = code.here();
    const auto thumb = code.jump_if_bit_set(host::target, 0);
    code.logic_value(Logic::bit_and, host::target, host::target, *logical_immediate(~3U));
    code.aim_here(thumb);
    code.extract(host::scratch, host::target, 2, entry_bits);
    code.add_wide(host::scratch, host::blocks, host::scratch, Shift::lsl, 4);
    code.load_pair_wide(host::scratch2, host::scratch, host::scratch, 0);
    code.logic(Logic::exclusive_or, host::scratch2, host::scratch2, host::target);
    const auto absent = code.jump_if_not_zero(host::scratch2);
    code.jump_to(host::scratch);
    code.aim_here(absent);

    stubs_.lookup = code.here();
    code.set(host::scratch2, static_cast<std::uint32_t>(Reason::lookup));
    const auto from_lookup = code.jump();
    stubs_.interpret = code.here();
    code.set(host::scratch2, static_cast<std::uint32_t>(Reason::interpret_one));
    const auto from_interpret = code.jump();
    stubs_.out_of_time = code.here();
    code.set(host::scratch2, static_cast<std::uint32_t>(Reason::interpret_rest));
    code.aim_here(from_lookup);
    code.aim_here(from_interpret);
    emit_departure(code);

    broken_ = !code_.write(0, code.code());
    first_free_ = code.here();
    reset();
}

void Recompiler::reset() {
    places_.clear();
    waiting_.clear();
    entries_.fill({});
    next_ = first_free_;
    version_ = code_version();
}

const std::uint32_t* Recompiler::compile(std::uint32_t target) {
    if (next_ + largest_block > code_.size()) reset();
    if (!compiler_.compile(target, next_)) return nullptr;
    auto code = compiler_.code();
    const auto begin = next_;
    places_.emplace(target, begin);
    const auto distance = [](std::size_t from, std::size_t to) { return static_cast<std::int64_t>(to) - static_cast<std::int64_t>(from); };
    for (const auto& link : compiler_.links()) {
        if (const auto known = places_.find(link.target); known != places_.end())
            code[link.place] = Assembler::aimed(code[link.place], distance(begin + link.place, known->second));
        else waiting_[link.target].push_back(begin + link.place);
    }
    next_ += code.size();
    broken_ = !code_.write(begin, code);
    if (const auto jumps = waiting_.find(target); jumps != waiting_.end()) {
        for (const auto place : jumps->second) {
            const std::array jump{Assembler::aimed(*code_.at(place), distance(place, begin))};
            broken_ = broken_ || !code_.write(place, jump);
        }
        waiting_.erase(jumps);
    }
    return broken_ ? nullptr : code_.at(begin);
}

const std::uint32_t* Recompiler::find(std::uint32_t target) {
    const auto known = places_.find(target);
    const auto* code = known != places_.end() ? code_.at(known->second) : compile(target);
    if (code != nullptr) entries_[(target >> 2U) % entry_count] = {target, code};
    return code;
}

Recompiler::Stop Recompiler::run(void* state, std::uint32_t target, std::uint32_t remaining) {
    if (version_ != code_version()) reset();
    const auto& space = memory_.space();
    for (;;) {
        target = aligned(target);
        const auto* code = broken_ ? nullptr : find(target);
        if (code == nullptr) return {target, remaining, Reason::interpret_rest};
        const auto enter = reinterpret_cast<Enter>(reinterpret_cast<std::uintptr_t>(code_.at(0)));
        const auto result = enter(state, space.readable_pages(), space.writable_pages(), entries_.data(), code, remaining);
        target = static_cast<std::uint32_t>(result.target);
        remaining = static_cast<std::uint32_t>(result.rest);
        const auto reason = static_cast<Reason>(result.rest >> 32U);
        if (reason != Reason::lookup) return {target, remaining, reason};
    }
}

} // namespace ravenemu::n3ds::recompiler
