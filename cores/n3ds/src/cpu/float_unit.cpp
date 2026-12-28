#include "cpu/float_unit.hpp"

#include "ravenemu/float_arithmetic.hpp"

#include <bit>
#include <cmath>
#include <limits>
#include <type_traits>

namespace ravenemu::n3ds {
namespace {

using floating::Bits;
using floating::Result;
using floating::Rounding;

// Drapeaux cumulés du FPSCR.
constexpr std::uint32_t invalid_operation = 1U << 0U;
constexpr std::uint32_t division_by_zero = 1U << 1U;
constexpr std::uint32_t overflow = 1U << 2U;
constexpr std::uint32_t underflow = 1U << 3U;
constexpr std::uint32_t inexact = 1U << 4U;
constexpr std::uint32_t input_denormal = 1U << 7U;

template <class F>
constexpr Bits<F> quiet_bit = Bits<F>{1} << (std::numeric_limits<F>::digits - 2);
template <class F>
constexpr Bits<F> sign_bit = Bits<F>{1} << (sizeof(F) * 8U - 1U);
template <class F>
constexpr Bits<F> default_nan_bits = ~sign_bit<F> & ~(quiet_bit<F> - 1U);

template <class F>
bool is_signalling(F value) noexcept {
    return std::isnan(value) && (std::bit_cast<Bits<F>>(value) & quiet_bit<F>) == 0;
}
template <class F>
F quieted(F value) noexcept { return std::bit_cast<F>(std::bit_cast<Bits<F>>(value) | quiet_bit<F>); }
// Par les bits : un NaN change de signe comme un nombre.
template <class F>
F negated(F value) noexcept { return std::bit_cast<F>(std::bit_cast<Bits<F>>(value) ^ sign_bit<F>); }

constexpr Rounding rounding_of(std::uint32_t control) noexcept {
    constexpr std::array modes{Rounding::nearest, Rounding::up, Rounding::down, Rounding::toward_zero};
    return modes[(control >> 22U) & 3U];
}

// Un numéro de registre : simple, quatre bits puis le bit bas ; double, quatre bits.
template <class F>
constexpr unsigned register_index(std::uint32_t opcode, unsigned field, unsigned low) noexcept {
    const auto number = (opcode >> field) & 15U;
    return sizeof(F) == 4 ? (number << 1U) | ((opcode >> low) & 1U) : number;
}

} // namespace

template <class F>
F FloatUnit::load(unsigned index) const noexcept {
    if constexpr (sizeof(F) == 4) return std::bit_cast<F>(words_[index]);
    else return std::bit_cast<F>(static_cast<std::uint64_t>(words_[index * 2U + 1U]) << 32U | words_[index * 2U]);
}

template <class F>
void FloatUnit::store(unsigned index, F value) noexcept {
    if constexpr (sizeof(F) == 4) {
        words_[index] = std::bit_cast<std::uint32_t>(value);
    } else {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        words_[index * 2U] = static_cast<std::uint32_t>(bits);
        words_[index * 2U + 1U] = static_cast<std::uint32_t>(bits >> 32U);
    }
}

// Un opérande dénormalisé vaut zéro si le programme l'a demandé.
template <class F>
F FloatUnit::flushed(F value) noexcept {
    if ((control_ & flush_to_zero) == 0 || !floating::is_subnormal(value)) return value;
    control_ |= input_denormal;
    return std::copysign(F{0}, value);
}

template <class F>
F FloatUnit::invalid() noexcept {
    control_ |= invalid_operation;
    return std::bit_cast<F>(default_nan_bits<F>);
}

// Un des deux opérandes est un NaN : le premier signalant passe avant, sinon le
// premier tout court ; toujours rendu silencieux.
template <class F>
F FloatUnit::propagate_nan(F left, F right) noexcept {
    const auto signalling = is_signalling(left) || is_signalling(right);
    if (signalling) control_ |= invalid_operation;
    if ((control_ & default_nan) != 0) return std::bit_cast<F>(default_nan_bits<F>);
    if (signalling) return quieted(is_signalling(left) ? left : right);
    return std::isnan(left) ? left : right;
}

// Arrondit et lève les drapeaux. `operation(mode)` rend le résultat arrondi
// selon ce mode. Un résultat est minuscule d'après sa valeur exacte, avant
// l'arrondi : arrondi au plus petit nombre normal, il faut le retrouver.
template <class F, class Operation>
F FloatUnit::round(Operation operation) noexcept {
    const Result<F> result = operation(rounding_of(control_));
    constexpr F smallest = std::numeric_limits<F>::min();
    const auto tiny = result.tiny || (result.inexact && std::fabs(result.value) == smallest &&
                                      std::fabs(operation(Rounding::toward_zero).value) < smallest);
    if (tiny) {
        if ((control_ & flush_to_zero) != 0) {
            control_ |= underflow;
            return std::copysign(F{0}, result.value);
        }
        if (result.inexact) control_ |= underflow;
    }
    if (result.overflow) control_ |= overflow;
    if (result.inexact) control_ |= inexact;
    return result.value;
}

template <class F>
F FloatUnit::add(F left, F right) noexcept {
    left = flushed(left);
    right = flushed(right);
    if (std::isnan(left) || std::isnan(right)) return propagate_nan(left, right);
    if (std::isinf(left) && std::isinf(right) && left != right) return invalid<F>();
    return round<F>([=](Rounding mode) { return floating::add(left, right, mode); });
}

template <class F>
F FloatUnit::multiply(F left, F right) noexcept {
    left = flushed(left);
    right = flushed(right);
    if (std::isnan(left) || std::isnan(right)) return propagate_nan(left, right);
    if ((std::isinf(left) && right == F{0}) || (left == F{0} && std::isinf(right))) return invalid<F>();
    return round<F>([=](Rounding mode) { return floating::multiply(left, right, mode); });
}

template <class F>
F FloatUnit::divide(F left, F right) noexcept {
    left = flushed(left);
    right = flushed(right);
    if (std::isnan(left) || std::isnan(right)) return propagate_nan(left, right);
    if ((std::isinf(left) && std::isinf(right)) || (left == F{0} && right == F{0})) return invalid<F>();
    if (right == F{0} && !std::isinf(left)) control_ |= division_by_zero;
    return round<F>([=](Rounding mode) { return floating::divide(left, right, mode); });
}

template <class F>
F FloatUnit::square_root(F value) noexcept {
    value = flushed(value);
    if (std::isnan(value)) return propagate_nan(value, value);
    if (value < F{0}) return invalid<F>();
    return round<F>([=](Rounding mode) { return floating::square_root(value, mode); });
}

// Simple vers double, exact ; ou double vers simple, arrondi. Un NaN garde son
// signe et le haut de sa fraction.
template <class F, class Source>
F FloatUnit::convert(Source value) noexcept {
    value = flushed(value);
    if (std::isnan(value)) {
        const auto bits = std::bit_cast<Bits<Source>>(propagate_nan(value, value));
        Bits<F> fraction{};
        if constexpr (sizeof(F) == 4) fraction = static_cast<Bits<F>>(bits >> 29U) & (quiet_bit<F> - 1U);
        else fraction = static_cast<Bits<F>>(bits & (quiet_bit<Source> - 1U)) << 29U;
        const auto sign = (bits & sign_bit<Source>) != 0 ? sign_bit<F> : Bits<F>{0};
        return std::bit_cast<F>(sign | default_nan_bits<F> | fraction);
    }
    if constexpr (sizeof(F) == 4) return round<F>([=](Rounding mode) { return floating::narrow(value, mode); });
    else return static_cast<F>(value);
}

// FMAC et ses variantes : le produit est arrondi avant l'addition.
template <class F>
F FloatUnit::arithmetic(std::uint32_t operation, F destination, F left, F right) noexcept {
    switch (operation) {
    case 0: return add(destination, multiply(left, right));
    case 1: return add(destination, negated(multiply(left, right)));
    case 2: return add(negated(destination), multiply(left, right));
    case 3: return add(negated(destination), negated(multiply(left, right)));
    case 4: return multiply(left, right);
    case 5: return negated(multiply(left, right));
    case 6: return add(left, right);
    case 7:
        // Un NaN soustrait garde son signe.
        return std::isnan(right) ? add(left, right) : add(left, negated(right));
    default: return divide(left, right);
    }
}

template <class F>
void FloatUnit::compare(F left, F right, bool strict) noexcept {
    left = flushed(left);
    right = flushed(right);
    std::uint32_t flags = 2;  // plus grand : C
    if (std::isnan(left) || std::isnan(right)) {
        if (strict || is_signalling(left) || is_signalling(right)) control_ |= invalid_operation;
        flags = 3;  // non ordonnés : C et V
    } else if (left == right) {
        flags = 6;  // égaux : Z et C
    } else if (left < right) {
        flags = 8;  // plus petit : N
    }
    control_ = (control_ & 0x0fff'ffffU) | flags << 28U;
}

template <class F>
void FloatUnit::to_integer(unsigned target, F value, bool is_signed, bool truncate) noexcept {
    value = flushed(value);
    const double low = is_signed ? -2147483648.0 : 0.0;
    const double high = is_signed ? 2147483647.0 : 4294967295.0;
    std::uint32_t result{};
    if (std::isnan(value)) {
        control_ |= invalid_operation;
    } else {
        const auto whole = floating::to_integral(value, truncate ? Rounding::toward_zero : rounding_of(control_));
        const auto wide = static_cast<double>(whole);
        if (wide < low || wide > high) {
            control_ |= invalid_operation;
            result = wide < low ? (is_signed ? 0x8000'0000U : 0U) : (is_signed ? 0x7fff'ffffU : 0xffff'ffffU);
        } else {
            if (whole != value) control_ |= inexact;
            result = static_cast<std::uint32_t>(static_cast<std::int64_t>(wide));
        }
    }
    words_[target] = result;
}

template <class F>
void FloatUnit::from_integer(unsigned target, std::uint32_t value, bool is_signed) noexcept {
    const auto wide = is_signed ? static_cast<std::int64_t>(static_cast<std::int32_t>(value)) : static_cast<std::int64_t>(value);
    store(target, round<F>([=](Rounding mode) { return floating::from_integer<F>(wide, mode); }));
}

// Opérations à un opérande, comparaisons et conversions. Seules les quatre
// premières parcourent les vecteurs.
template <class F>
bool FloatUnit::extension(std::uint32_t opcode) noexcept {
    const auto operation = ((opcode >> 15U) & 0x1eU) | ((opcode >> 7U) & 1U);
    const auto target = register_index<F>(opcode, 12, 22);
    const auto source = register_index<F>(opcode, 0, 5);
    const auto single_target = register_index<float>(opcode, 12, 22);
    const auto single_source = register_index<float>(opcode, 0, 5);
    switch (operation) {
    case 0x08:
    case 0x09: compare(load<F>(target), load<F>(source), (operation & 1U) != 0); return true;
    case 0x0a:
    case 0x0b: compare(load<F>(target), F{0}, (operation & 1U) != 0); return true;
    case 0x0f:
        if constexpr (sizeof(F) == 4) store(register_index<double>(opcode, 12, 22), convert<double>(load<F>(source)));
        else store(single_target, convert<float>(load<F>(source)));
        return true;
    case 0x10:
    case 0x11: from_integer<F>(target, words_[single_source], (operation & 1U) != 0); return true;
    case 0x18:
    case 0x19:
    case 0x1a:
    case 0x1b: to_integer(single_target, load<F>(source), (operation & 2U) != 0, (operation & 1U) != 0); return true;
    default: return false;
    }
}

template <class F>
bool FloatUnit::compute_format(std::uint32_t opcode) noexcept {
    const auto operation = ((opcode >> 20U) & 8U) | ((opcode >> 19U) & 6U) | ((opcode >> 6U) & 1U);
    const auto one_operand = operation == 15 && ((opcode >> 17U) & 7U) == 0;
    if (operation == 15 && !one_operand) return extension<F>(opcode);
    if (operation > 8 && !one_operand) return false;
    auto target = register_index<F>(opcode, 12, 22);
    auto left = register_index<F>(opcode, 16, 7);
    auto right = register_index<F>(opcode, 0, 5);
    // Un vecteur reste dans sa banque de 8 simples ou 4 doubles. La première
    // banque ne tient que des scalaires : comme destination, elle réduit
    // l'opération à un élément ; comme second opérande, elle sert à tous.
    constexpr unsigned bank = sizeof(F) == 4 ? 8 : 4;
    const auto stride = ((control_ >> 20U) & 3U) == 3U ? 2U : 1U;
    const auto next = [stride](unsigned index) { return (index & ~(bank - 1U)) | ((index + stride) & (bank - 1U)); };
    auto remaining = target < bank ? 1U : ((control_ >> 16U) & 7U) + 1U;
    const auto scalar_right = right < bank;
    for (;;) {
        const auto value = load<F>(right);
        if (one_operand) {
            const auto bits = std::bit_cast<Bits<F>>(value);
            switch (((opcode >> 15U) & 2U) | ((opcode >> 7U) & 1U)) {
            case 0: store(target, value); break;
            case 1: store(target, std::bit_cast<F>(bits & ~sign_bit<F>)); break;
            case 2: store(target, negated(value)); break;
            default: store(target, square_root(value)); break;
            }
        } else {
            store(target, arithmetic(operation, load<F>(target), load<F>(left), value));
        }
        if (--remaining == 0) return true;
        target = next(target);
        left = next(left);
        if (!scalar_right) right = next(right);
    }
}

bool FloatUnit::compute(std::uint32_t opcode) noexcept {
    return ((opcode >> 8U) & 1U) != 0 ? compute_format<double>(opcode) : compute_format<float>(opcode);
}

// FMSR, FMRS, FMDLR, FMDHR, FMRDL, FMRDH : un mot entre un registre entier et un
// registre flottant. FMXR, FMRX : registres système ; FMRX vers R15 (FMSTAT)
// donne les drapeaux de la comparaison au CPSR.
bool FloatUnit::move_register(std::uint32_t opcode, arm::Registers& regs) noexcept {
    const auto operation = (opcode >> 21U) & 7U;
    const auto to_arm = ((opcode >> 20U) & 1U) != 0;
    const auto rd = (opcode >> 12U) & 15U;
    const auto number = (opcode >> 16U) & 15U;
    const auto is_double = ((opcode >> 8U) & 1U) != 0;
    if (operation < (is_double ? 2U : 1U)) {
        const auto index = number * 2U + (is_double ? operation : (opcode >> 7U) & 1U);
        if (to_arm) regs.r[rd] = words_[index];
        else words_[index] = regs.r[rd];
        return true;
    }
    if (is_double || operation != 7) return false;
    if (!to_arm) {
        if (number == 1) set_control(regs.r[rd]);
        return number <= 1;  // FPSID ne s'écrit pas, sans erreur
    }
    std::uint32_t value{};
    switch (number) {
    case 0: value = 0x4101'20b4U; break;  // FPSID : VFP11 de l'ARM11 MPCore
    case 1: value = control_; break;
    case 6: value = 0; break;             // MVFR1
    case 7: value = 0x1111'1111U; break;  // MVFR0
    default: return false;                // réservés au système
    }
    if (rd == 15) regs.set_cpsr(value, 0xf000'0000U);
    else regs.r[rd] = value;
    return true;
}

// FMSRR, FMRRS, FMDRR, FMRRD : deux registres d'un coup.
bool FloatUnit::move_pair(std::uint32_t opcode, arm::Registers& regs) noexcept {
    if (((opcode >> 22U) & 1U) == 0 || (opcode & 0xd0U) != 0x10U) return false;
    const auto low_bit = (opcode >> 5U) & 1U;
    const auto is_double = ((opcode >> 8U) & 1U) != 0;
    const auto first = ((opcode & 15U) << 1U) | low_bit;
    if ((is_double && low_bit != 0) || first == 31) return false;
    auto& low = regs.r[(opcode >> 12U) & 15U];
    auto& high = regs.r[(opcode >> 16U) & 15U];
    if (((opcode >> 20U) & 1U) != 0) {
        low = words_[first];
        high = words_[first + 1U];
    } else {
        words_[first] = low;
        words_[first + 1U] = high;
    }
    return true;
}

} // namespace ravenemu::n3ds
