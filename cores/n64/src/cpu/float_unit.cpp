#include "cpu/float_unit.hpp"

namespace ravenemu::n64 {
namespace {

using floating::Bits;
using floating::Result;
using floating::Rounding;

constexpr std::uint32_t control_mask = 0x0183FFFF;
constexpr std::uint32_t cause_field = 0x0003F000;
constexpr std::uint32_t flush_subnormals = 0x01000000;
constexpr unsigned cause_shift = 12;
constexpr unsigned enable_shift = 7;
constexpr unsigned flag_shift = 2;

constexpr unsigned target_of(std::uint32_t instruction) noexcept { return (instruction >> 6U) & 31U; }
constexpr unsigned source_of(std::uint32_t instruction) noexcept { return (instruction >> 11U) & 31U; }
constexpr unsigned second_of(std::uint32_t instruction) noexcept { return (instruction >> 16U) & 31U; }

// Le VR4300 suit l'ancienne convention de MIPS : le bit haut de la fraction
// levé dit « signalant », à l'inverse des processeurs actuels.
template <class F>
bool is_signalling(F value) noexcept {
    constexpr Bits<F> bit = Bits<F>{1} << (std::numeric_limits<F>::digits - 2);
    return std::isnan(value) && (std::bit_cast<Bits<F>>(value) & bit) != 0;
}

template <class F>
bool is_refused(F value) noexcept { return floating::is_subnormal(value) || is_signalling(value); }

template <class F>
constexpr Bits<F> produced_nan = sizeof(F) == 4 ? Bits<F>{0x7FBFFFFFU} : static_cast<Bits<F>>(0x7FF7FFFFFFFFFFFFULL);

} // namespace

std::uint32_t FloatUnit::read_word(unsigned index) const noexcept {
    if (full_ || (index & 1U) == 0) return static_cast<std::uint32_t>(registers_[index]);
    return static_cast<std::uint32_t>(registers_[index & ~1U] >> 32U);
}

void FloatUnit::write_word(unsigned index, std::uint32_t value) noexcept {
    if (full_ || (index & 1U) == 0) {
        registers_[index] = (registers_[index] & 0xFFFFFFFF00000000ULL) | value;
    } else {
        auto& pair = registers_[index & ~1U];
        pair = (pair & 0xFFFFFFFFULL) | (static_cast<std::uint64_t>(value) << 32U);
    }
}

// Les opérations 32 bits lisent toujours la moitié basse. Sans registres
// entiers, le premier opérande perd le bit bas de son numéro, pas le second.
template <class F>
F FloatUnit::source(unsigned index) const noexcept {
    return std::bit_cast<F>(static_cast<Bits<F>>(registers_[full_ ? index : index & ~1U]));
}

template <class F>
F FloatUnit::second(unsigned index) const noexcept {
    return std::bit_cast<F>(static_cast<Bits<F>>(registers_[index]));
}

template <class F>
void FloatUnit::store(unsigned index, F value) noexcept { registers_[index] = std::bit_cast<Bits<F>>(value); }

std::uint32_t FloatUnit::read_control(unsigned index) const noexcept {
    if (index == 31) return control_;
    return index == 0 ? 0x00000A00U : 0U;
}

bool FloatUnit::write_control(unsigned index, std::uint32_t value) noexcept {
    if (index != 31) return true;
    control_ = value & control_mask;
    const std::uint32_t causes = (control_ >> cause_shift) & 0x3FU;
    const std::uint32_t enabled = ((control_ >> enable_shift) & 0x1FU) | unimplemented;
    return (causes & enabled) == 0;
}

bool FloatUnit::refuse() noexcept { return settle(unimplemented); }

// Pose les causes d'une opération. Vrai si son résultat peut être écrit ; ses
// causes rejoignent alors les drapeaux, qui s'accumulent.
bool FloatUnit::settle(std::uint32_t causes) noexcept {
    control_ = (control_ & ~cause_field) | (causes << cause_shift);
    const std::uint32_t enabled = ((control_ >> enable_shift) & 0x1FU) | unimplemented;
    if ((causes & enabled) != 0) return false;
    control_ |= causes << flag_shift;
    return true;
}

template <class F>
bool FloatUnit::deliver_nan(unsigned target) noexcept {
    if (!settle(invalid)) return false;
    registers_[target] = produced_nan<F>;
    return true;
}

template <class F>
bool FloatUnit::deliver(unsigned target, Result<F> result, std::uint32_t causes) noexcept {
    if (result.tiny) {
        // Sans vidage des dénormalisés, ou si le jeu veut en être prévenu, le
        // circuit renonce.
        const auto enabled = (control_ >> enable_shift) & 0x1FU;
        if ((control_ & flush_subnormals) == 0 || (enabled & (underflow | inexact)) != 0) return settle(unimplemented);
        const bool negative = std::signbit(result.value);
        const F smallest = std::numeric_limits<F>::min();
        result.value = negative ? -F{0} : F{0};
        if (rounding() == Rounding::up && !negative) result.value = smallest;
        if (rounding() == Rounding::down && negative) result.value = -smallest;
        causes |= underflow | inexact;
    }
    if (result.overflow) causes |= overflow;
    if (result.inexact) causes |= inexact;
    if (!settle(causes)) return false;
    store(target, result.value);
    return true;
}

template <class F>
bool FloatUnit::arithmetic(std::uint32_t instruction) noexcept {
    const auto target = target_of(instruction);
    const F a = source<F>(source_of(instruction));
    F b = second<F>(second_of(instruction));
    if (is_refused(a) || is_refused(b)) return settle(unimplemented);
    if (std::isnan(a) || std::isnan(b)) return deliver_nan<F>(target);
    switch (instruction & 3U) {
    case 1: b = -b; [[fallthrough]];
    case 0:
        if (std::isinf(a) && std::isinf(b) && a != b) return deliver_nan<F>(target);
        return deliver(target, floating::add(a, b, rounding()), 0);
    case 2:
        if ((std::isinf(a) && b == F{0}) || (a == F{0} && std::isinf(b))) return deliver_nan<F>(target);
        return deliver(target, floating::multiply(a, b, rounding()), 0);
    default:
        if ((std::isinf(a) && std::isinf(b)) || (a == F{0} && b == F{0})) return deliver_nan<F>(target);
        return deliver(target, floating::divide(a, b, rounding()), b == F{0} && std::isfinite(a) ? division_by_zero : 0U);
    }
}

template <class F>
bool FloatUnit::unary(std::uint32_t instruction) noexcept {
    const auto target = target_of(instruction);
    const F value = source<F>(source_of(instruction));
    const auto function = instruction & 7U;
    if (function == 6) { // MOV copie les 64 bits sans rien regarder
        registers_[target] = registers_[full_ ? source_of(instruction) : source_of(instruction) & ~1U];
        return true;
    }
    if (is_refused(value)) return settle(unimplemented);
    if (std::isnan(value)) return deliver_nan<F>(target);
    if (function == 4) {
        if (value < F{0}) return deliver_nan<F>(target);
        return deliver(target, floating::square_root(value, rounding()), 0);
    }
    return deliver(target, Result<F>{function == 5 ? std::fabs(value) : -value}, 0);
}

template <class F>
bool FloatUnit::compare(std::uint32_t instruction) noexcept {
    const F a = source<F>(source_of(instruction));
    const F b = second<F>(second_of(instruction));
    const bool unordered = std::isnan(a) || std::isnan(b);
    // Les huit dernières comparaisons refusent tout NaN, les autres seulement
    // un NaN signalant.
    const bool strict = (instruction & 8U) != 0;
    const bool invalid_operand = unordered && (strict || is_signalling(a) || is_signalling(b));
    if (!settle(invalid_operand ? invalid : 0U)) return false;
    const bool met = ((instruction & 4U) != 0 && a < b) || ((instruction & 2U) != 0 && a == b) || ((instruction & 1U) != 0 && unordered);
    control_ = met ? control_ | condition : control_ & ~condition;
    return true;
}

template <class F, class Integer>
bool FloatUnit::to_integer(std::uint32_t instruction, Rounding mode) noexcept {
    const F value = source<F>(source_of(instruction));
    // Vers 64 bits, le circuit ne sait pas dépasser 53 bits.
    constexpr F limit = sizeof(Integer) == 4 ? F{2147483648.0} : F{9007199254740992.0};
    if (floating::is_subnormal(value) || !std::isfinite(value)) return settle(unimplemented);
    const F whole = floating::to_integral(value, mode);
    const bool fits = sizeof(Integer) == 4 ? whole >= -limit && whole < limit : whole > -limit && whole < limit;
    if (!fits) return settle(unimplemented);
    if (!settle(whole != value ? inexact : 0U)) return false;
    using Unsigned = std::make_unsigned_t<Integer>;
    registers_[target_of(instruction)] = static_cast<Unsigned>(static_cast<Integer>(whole));
    return true;
}

template <class F>
bool FloatUnit::change_format(std::uint32_t instruction) noexcept {
    using Other = std::conditional_t<sizeof(F) == 4, double, float>;
    const F value = source<F>(source_of(instruction));
    const auto target = target_of(instruction);
    if (is_refused(value)) return settle(unimplemented);
    if (std::isnan(value)) return deliver_nan<Other>(target);
    if constexpr (sizeof(F) == 4) return deliver(target, Result<double>{static_cast<double>(value)}, 0);
    else return deliver(target, floating::narrow(value, rounding()), 0);
}

template <class F>
bool FloatUnit::execute_format(std::uint32_t instruction) noexcept {
    const auto function = instruction & 0x3FU;
    if (function < 4) return arithmetic<F>(instruction);
    if (function < 8) return unary<F>(instruction);
    if (function < 16) {
        constexpr std::array modes{Rounding::nearest, Rounding::toward_zero, Rounding::up, Rounding::down};
        const auto mode = modes[function & 3U];
        return function < 12 ? to_integer<F, std::int64_t>(instruction, mode) : to_integer<F, std::int32_t>(instruction, mode);
    }
    if (function >= 0x30) return compare<F>(instruction);
    switch (function) {
    case 0x20: return sizeof(F) == 8 ? change_format<F>(instruction) : refuse();
    case 0x21: return sizeof(F) == 4 ? change_format<F>(instruction) : refuse();
    case 0x24: return to_integer<F, std::int32_t>(instruction, rounding());
    case 0x25: return to_integer<F, std::int64_t>(instruction, rounding());
    default: return refuse();
    }
}

template <class Integer>
bool FloatUnit::execute_integer(std::uint32_t instruction) noexcept {
    const auto raw = registers_[full_ ? source_of(instruction) : source_of(instruction) & ~1U];
    const auto value = static_cast<std::int64_t>(static_cast<Integer>(raw));
    const auto target = target_of(instruction);
    constexpr std::int64_t limit = std::int64_t{1} << 55U;
    if (value >= limit || value < -limit) return settle(unimplemented);
    switch (instruction & 0x3FU) {
    case 0x20: return deliver(target, floating::from_integer<float>(value, rounding()), 0);
    case 0x21: return deliver(target, floating::from_integer<double>(value, rounding()), 0);
    default: return refuse();
    }
}

bool FloatUnit::execute(std::uint32_t instruction) noexcept {
    switch ((instruction >> 21U) & 31U) {
    case 16: return execute_format<float>(instruction);
    case 17: return execute_format<double>(instruction);
    case 20: return execute_integer<std::int32_t>(instruction);
    case 21: return execute_integer<std::int64_t>(instruction);
    default: return refuse();
    }
}

} // namespace ravenemu::n64
