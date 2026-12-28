#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// Assembleur des instructions ARM64 dont le recompilateur a besoin. Écrit
// d'après le manuel de référence de l'architecture ARM (DDI 0487). Les registres
// entiers sont vus sur 32 bits, sauf les fonctions en `_wide`, sur 64.
namespace ravenemu::n3ds::recompiler {

// Un registre de l'hôte, entier ou flottant ; 31 vaut zéro (ou la pile, comme base).
using Host = unsigned;
inline constexpr Host zero = 31;
inline constexpr Host stack = 31;

enum class Shift : std::uint32_t { lsl = 0, lsr = 1, asr = 2, ror = 3 };
enum class Logic : std::uint32_t { bit_and = 0, bit_or = 1, exclusive_or = 2, bit_and_flags = 3 };
// Largeur d'un accès, en puissance de deux.
enum class Width : std::uint32_t { byte = 0, half = 1, word = 2, wide = 3 };
enum class FloatOp : std::uint32_t { multiply = 0, divide = 1, add = 2, subtract = 3, negated_multiply = 8 };
enum class FloatMove : std::uint32_t { copy = 0, absolute = 1, negate = 2, square_root = 3 };

// Constante logique (AND, ORR, EOR) : une suite de uns, tournée et répétée par
// tranches de 2 à 32 bits. Rend les champs immr et imms, ou rien.
[[nodiscard]] constexpr std::optional<std::uint32_t> logical_immediate(std::uint32_t value) noexcept {
    if (value == 0 || value == ~0U) return std::nullopt;
    for (std::uint32_t size = 2; size <= 32; size *= 2) {
        const auto mask = size == 32 ? ~0U : (1U << size) - 1U;
        const auto element = value & mask;
        auto repeated = element;
        for (auto width = size; width < 32; width *= 2) repeated |= repeated << width;
        if (repeated != value) continue;
        const auto ones = static_cast<std::uint32_t>(std::popcount(element));
        const auto run = (1U << ones) - 1U;
        for (std::uint32_t rotation = 0; rotation < size; ++rotation) {
            const auto turned = rotation == 0 ? run : ((run >> rotation) | (run << (size - rotation))) & mask;
            if (turned == element) return (rotation << 16U) | (((~(size * 2U - 1U) & 0x3fU) | (ones - 1U)) << 10U);
        }
        return std::nullopt;
    }
    return std::nullopt;
}

class Assembler {
public:
    // Place d'une instruction dans le bloc, en mots.
    using Place = std::size_t;

    [[nodiscard]] Place here() const noexcept { return code_.size(); }
    [[nodiscard]] const std::vector<std::uint32_t>& code() const noexcept { return code_; }
    void clear() noexcept { code_.clear(); }
    void emit(std::uint32_t instruction) { code_.push_back(instruction); }

    // --- Sauts : relatifs, en mots ; `aim` règle un saut déjà écrit. ---
    Place jump() { return put(0x1400'0000U); }
    Place jump_if(unsigned condition) { return put(0x5400'0000U | condition); }
    Place jump_if_zero(Host value) { return put(0x3400'0000U | value); }
    Place jump_if_not_zero(Host value) { return put(0x3500'0000U | value); }
    Place jump_if_zero_wide(Host value) { return put(0xb400'0000U | value); }
    Place jump_if_bit_set(Host value, unsigned bit) { return put(0x3700'0000U | (bit << 19U) | value); }
    void aim(Place from, Place to) noexcept { code_[from] = aimed(code_[from], static_cast<std::int64_t>(to) - static_cast<std::int64_t>(from)); }
    void aim_here(Place from) noexcept { aim(from, here()); }
    // Complète la constante d'une addition ou d'une soustraction écrite avec 0.
    void complete_value(Place place, std::uint32_t value) noexcept { code_[place] |= value << 10U; }
    [[nodiscard]] static std::uint32_t aimed(std::uint32_t instruction, std::int64_t distance) noexcept {
        const auto bits = static_cast<std::uint32_t>(distance);
        if ((instruction & 0x7c00'0000U) == 0x1400'0000U) return (instruction & 0xfc00'0000U) | (bits & 0x03ff'ffffU);
        if ((instruction & 0x7e00'0000U) == 0x3600'0000U) return (instruction & ~0x0007'ffe0U) | ((bits & 0x3fffU) << 5U);
        return (instruction & ~0x00ff'ffe0U) | ((bits & 0x7'ffffU) << 5U);
    }
    void jump_to(Host target) { emit(0xd61f'0000U | (target << 5U)); }
    void leave() { emit(0xd65f'03c0U); }

    // --- Entiers ---
    void set(Host rd, std::uint32_t value) {
        if ((value >> 16U) == 0) emit(0x5280'0000U | (value << 5U) | rd);
        else if ((~value >> 16U) == 0) emit(0x1280'0000U | (~value << 5U) | rd);
        else if (const auto fields = logical_immediate(value)) emit(0x3200'0000U | *fields | (zero << 5U) | rd);
        else {
            emit(0x52a0'0000U | ((value >> 16U) << 5U) | rd);
            if ((value & 0xffffU) != 0) emit(0x7280'0000U | ((value & 0xffffU) << 5U) | rd);
        }
    }
    void move(Host rd, Host rm) {
        if (rd != rm) emit(0x2a00'03e0U | (rm << 16U) | rd);
    }
    void move_wide(Host rd, Host rm) { emit(0xaa00'03e0U | (rm << 16U) | rd); }
    void add(Host rd, Host rn, Host rm, Shift shift = Shift::lsl, unsigned amount = 0, bool flags = false) {
        emit(0x0b00'0000U | sum(rd, rn, rm, shift, amount, flags));
    }
    void subtract(Host rd, Host rn, Host rm, Shift shift = Shift::lsl, unsigned amount = 0, bool flags = false) {
        emit(0x4b00'0000U | sum(rd, rn, rm, shift, amount, flags));
    }
    void add_wide(Host rd, Host rn, Host rm, Shift shift = Shift::lsl, unsigned amount = 0) {
        emit(0x8b00'0000U | sum(rd, rn, rm, shift, amount, false));
    }
    void subtract_wide(Host rd, Host rn, Host rm) { emit(0xcb00'0000U | sum(rd, rn, rm, Shift::lsl, 0, false)); }
    // `value` : 12 bits, décalés de 12 si `high`. Sans drapeaux, 31 est ici la pile.
    void add_value(Host rd, Host rn, std::uint32_t value, bool high = false, bool flags = false) {
        emit(0x1100'0000U | value_fields(rd, rn, value, high, flags));
    }
    void subtract_value(Host rd, Host rn, std::uint32_t value, bool high = false, bool flags = false) {
        emit(0x5100'0000U | value_fields(rd, rn, value, high, flags));
    }
    // Agrandit la pile (négatif) ou la rend, par multiples de 16 octets.
    void move_stack(int bytes) {
        emit((bytes < 0 ? 0xd100'0000U : 0x9100'0000U) | value_fields(stack, stack, static_cast<std::uint32_t>(bytes < 0 ? -bytes : bytes), false, false));
    }
    void add_with_carry(Host rd, Host rn, Host rm, bool flags) { emit(0x1a00'0000U | three(rd, rn, rm) | (flags ? 1U << 29U : 0U)); }
    void subtract_with_carry(Host rd, Host rn, Host rm, bool flags) { emit(0x5a00'0000U | three(rd, rn, rm) | (flags ? 1U << 29U : 0U)); }
    void logic(Logic operation, Host rd, Host rn, Host rm, Shift shift = Shift::lsl, unsigned amount = 0, bool inverted = false) {
        emit(0x0a00'0000U | (static_cast<std::uint32_t>(operation) << 29U) | (static_cast<std::uint32_t>(shift) << 22U) |
             (inverted ? 1U << 21U : 0U) | (amount << 10U) | three(rd, rn, rm));
    }
    // `fields` : rendus par logical_immediate.
    void logic_value(Logic operation, Host rd, Host rn, std::uint32_t fields) {
        emit(0x1200'0000U | (static_cast<std::uint32_t>(operation) << 29U) | fields | (rn << 5U) | rd);
    }
    void or_wide(Host rd, Host rn, Host rm, unsigned left) { emit(0xaa00'0000U | (left << 10U) | three(rd, rn, rm)); }

    // Champs de bits : UBFM, SBFM, BFM.
    void extract(Host rd, Host rn, unsigned first, unsigned count) { emit(0x5300'0000U | field(rd, rn, first, first + count - 1U)); }
    void extract_signed(Host rd, Host rn, unsigned first, unsigned count) { emit(0x1300'0000U | field(rd, rn, first, first + count - 1U)); }
    void insert(Host rd, Host rn, unsigned at, unsigned count) { emit(0x3300'0000U | field(rd, rn, (32U - at) & 31U, count - 1U)); }
    void shift(Host rd, Host rn, Shift kind, unsigned amount) {
        switch (kind) {
        case Shift::lsl: emit(0x5300'0000U | field(rd, rn, (32U - amount) & 31U, 31U - amount)); break;
        case Shift::lsr: emit(0x5300'0000U | field(rd, rn, amount, 31)); break;
        case Shift::asr: emit(0x1300'0000U | field(rd, rn, amount, 31)); break;
        default: join(rd, rn, rn, amount); break;
        }
    }
    void shift_by(Host rd, Host rn, Shift kind, Host amount) { emit(0x1ac0'2000U | (static_cast<std::uint32_t>(kind) << 10U) | three(rd, rn, amount)); }
    void shift_by_wide(Host rd, Host rn, Shift kind, Host amount) { emit(0x9ac0'2000U | (static_cast<std::uint32_t>(kind) << 10U) | three(rd, rn, amount)); }
    void shift_right_wide(Host rd, Host rn, unsigned amount) { emit(0xd340'0000U | field(rd, rn, amount, 63)); }
    void shift_right_signed_wide(Host rd, Host rn, unsigned amount) { emit(0x9340'0000U | field(rd, rn, amount, 63)); }
    void shift_left_wide(Host rd, Host rn, unsigned amount) { emit(0xd340'0000U | field(rd, rn, 64U - amount, 63U - amount)); }
    void extend_word(Host rd, Host rn) { emit(0x9340'7c00U | (rn << 5U) | rd); }
    // Les 32 bits de high:low à partir du bit `low_bit`.
    void join(Host rd, Host high, Host low, unsigned low_bit) { emit(0x1380'0000U | (low_bit << 10U) | three(rd, high, low)); }

    void reverse_bytes(Host rd, Host rn) { emit(0x5ac0'0800U | (rn << 5U) | rd); }
    void reverse_halves(Host rd, Host rn) { emit(0x5ac0'0400U | (rn << 5U) | rd); }
    void count_leading_zeros(Host rd, Host rn) { emit(0x5ac0'1000U | (rn << 5U) | rd); }

    void multiply_add(Host rd, Host rn, Host rm, Host ra) { emit(0x1b00'0000U | (ra << 10U) | three(rd, rn, rm)); }
    void multiply_add_wide(Host rd, Host rn, Host rm, Host ra, bool is_signed) {
        emit((is_signed ? 0x9b20'0000U : 0x9ba0'0000U) | (ra << 10U) | three(rd, rn, rm));
    }
    void multiply_subtract_wide(Host rd, Host rn, Host rm, Host ra) { emit(0x9b20'8000U | (ra << 10U) | three(rd, rn, rm)); }

    void set_if(Host rd, unsigned condition) { emit(0x1a9f'07e0U | ((condition ^ 1U) << 12U) | rd); }
    void read_flags(Host rd) { emit(0xd53b'4200U | rd); }
    void write_flags(Host rn) { emit(0xd51b'4200U | rn); }

    // --- Mémoire ---
    void load(Width width, Host rt, Host base, std::uint32_t offset) { emit(0x3940'0000U | placed(width, rt, base, offset)); }
    void store(Width width, Host rt, Host base, std::uint32_t offset) { emit(0x3900'0000U | placed(width, rt, base, offset)); }
    void load_at(Width width, Host rt, Host base, Host index, bool scaled = false) { emit(0x3860'6800U | indexed(width, rt, base, index, scaled)); }
    void load_signed_at(Width width, Host rt, Host base, Host index) { emit(0x38e0'6800U | indexed(width, rt, base, index, false)); }
    void store_at(Width width, Host rt, Host base, Host index) { emit(0x3820'6800U | indexed(width, rt, base, index, false)); }
    // `offset` en octets, multiple de la taille d'un registre.
    void load_pair(Host first, Host second, Host base, int offset) { emit(0x2940'0000U | pair(first, second, base, offset / 4)); }
    void store_pair(Host first, Host second, Host base, int offset) { emit(0x2900'0000U | pair(first, second, base, offset / 4)); }
    void load_pair_wide(Host first, Host second, Host base, int offset) { emit(0xa940'0000U | pair(first, second, base, offset / 8)); }
    void store_pair_wide(Host first, Host second, Host base, int offset) { emit(0xa900'0000U | pair(first, second, base, offset / 8)); }

    // --- Flottants : simples, ou doubles si `wide` ---
    void load_float(Host rt, Host base, std::uint32_t offset, bool wide = false) { emit(0x3d40'0000U | placed(wide ? Width::wide : Width::word, rt, base, offset)); }
    void store_float(Host rt, Host base, std::uint32_t offset, bool wide = false) { emit(0x3d00'0000U | placed(wide ? Width::wide : Width::word, rt, base, offset)); }
    void load_float_pair(Host first, Host second, Host base, int offset) { emit(0x2d40'0000U | pair(first, second, base, offset / 4)); }
    void store_float_pair(Host first, Host second, Host base, int offset) { emit(0x2d00'0000U | pair(first, second, base, offset / 4)); }
    void compute(FloatOp operation, Host rd, Host rn, Host rm, bool wide) {
        emit(0x1e20'0800U | format(wide) | (static_cast<std::uint32_t>(operation) << 12U) | three(rd, rn, rm));
    }
    void compute(FloatMove operation, Host rd, Host rn, bool wide) {
        emit(0x1e20'4000U | format(wide) | (static_cast<std::uint32_t>(operation) << 15U) | (rn << 5U) | rd);
    }
    void widen(Host rd, Host rn) { emit(0x1e22'c000U | (rn << 5U) | rd); }
    void narrow(Host rd, Host rn) { emit(0x1e62'4000U | (rn << 5U) | rd); }
    void compare(Host rn, Host rm, bool strict, bool wide) { emit(0x1e20'2000U | format(wide) | (rm << 16U) | (rn << 5U) | (strict ? 0x10U : 0U)); }
    void compare_zero(Host rn, bool strict, bool wide) { emit(0x1e20'2008U | format(wide) | (rn << 5U) | (strict ? 0x10U : 0U)); }
    void float_to_register(Host rd, Host rn) { emit(0x1e26'0000U | (rn << 5U) | rd); }
    void register_to_float(Host rd, Host rn) { emit(0x1e27'0000U | (rn << 5U) | rd); }
    // Entier rangé dans un registre entier, vers un flottant, et retour tronqué.
    void from_integer(Host rd, Host rn, bool is_signed, bool wide) { emit((is_signed ? 0x1e22'0000U : 0x1e23'0000U) | format(wide) | (rn << 5U) | rd); }
    void to_integer(Host rd, Host rn, bool is_signed, bool wide) { emit((is_signed ? 0x1e38'0000U : 0x1e39'0000U) | format(wide) | (rn << 5U) | rd); }
    void read_float_control(Host rd) { emit(0xd53b'4400U | rd); }
    void write_float_control(Host rn) { emit(0xd51b'4400U | rn); }
    void read_float_status(Host rd) { emit(0xd53b'4420U | rd); }
    void write_float_status(Host rn) { emit(0xd51b'4420U | rn); }

private:
    Place put(std::uint32_t instruction) {
        emit(instruction);
        return code_.size() - 1U;
    }
    static constexpr std::uint32_t three(Host rd, Host rn, Host rm) noexcept { return (rm << 16U) | (rn << 5U) | rd; }
    static constexpr std::uint32_t sum(Host rd, Host rn, Host rm, Shift shift, unsigned amount, bool flags) noexcept {
        return (flags ? 1U << 29U : 0U) | (static_cast<std::uint32_t>(shift) << 22U) | (amount << 10U) | three(rd, rn, rm);
    }
    static constexpr std::uint32_t value_fields(Host rd, Host rn, std::uint32_t value, bool high, bool flags) noexcept {
        return (flags ? 1U << 29U : 0U) | (high ? 1U << 22U : 0U) | (value << 10U) | (rn << 5U) | rd;
    }
    static constexpr std::uint32_t field(Host rd, Host rn, unsigned rotation, unsigned last) noexcept {
        return (rotation << 16U) | (last << 10U) | (rn << 5U) | rd;
    }
    static constexpr std::uint32_t placed(Width width, Host rt, Host base, std::uint32_t offset) noexcept {
        const auto size = static_cast<std::uint32_t>(width);
        return (size << 30U) | ((offset >> size) << 10U) | (base << 5U) | rt;
    }
    static constexpr std::uint32_t indexed(Width width, Host rt, Host base, Host index, bool scaled) noexcept {
        return (static_cast<std::uint32_t>(width) << 30U) | (scaled ? 1U << 12U : 0U) | three(rt, base, index);
    }
    static constexpr std::uint32_t pair(Host first, Host second, Host base, int units) noexcept {
        return ((static_cast<std::uint32_t>(units) & 0x7fU) << 15U) | (second << 10U) | (base << 5U) | first;
    }
    static constexpr std::uint32_t format(bool wide) noexcept { return wide ? 1U << 22U : 0U; }

    std::vector<std::uint32_t> code_;
};

} // namespace ravenemu::n3ds::recompiler
