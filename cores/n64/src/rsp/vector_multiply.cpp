#include "rsp/vector_state.hpp"

#include <algorithm>

// Multiplications et cumuls du RSP. L'accumulateur de 48 bits est en trois tiers
// de 16 bits, comme le lit VSAR : tout le calcul tient dans des voies de 16 bits.
namespace ravenemu::n64 {
namespace {

struct Wide {
    LaneVector high;   // bits 47 à 32
    LaneVector middle; // bits 31 à 16
    LaneVector low;    // bits 15 à 0
};

// Ce qu'une instruction ajoute à l'accumulateur.
using Product = Wide (*)(LaneVector s, LaneVector t) noexcept;

// Un produit de 32 bits, son signe étendu à 48.
Wide extend(LaneVector upper, LaneVector lower) noexcept { return {sign_of(upper), upper, lower}; }

// Moitié haute du produit d'un nombre signé et d'un autre qui ne l'est pas.
LaneVector multiply_high_mixed(LaneVector with_sign, LaneVector without) noexcept {
    return multiply_high_unsigned(with_sign, without) - (sign_of(with_sign) & without);
}

// Le double du produit de deux nombres signés.
Wide fraction(LaneVector s, LaneVector t) noexcept {
    const LaneVector upper = multiply_high_signed(s, t);
    const LaneVector lower = multiply_low(s, t);
    return {sign_of(upper), doubled(upper) | top_bit(lower), doubled(lower)};
}
// Le même, arrondi : 0x8000 de plus.
Wide rounded_fraction(LaneVector s, LaneVector t) noexcept {
    const Wide exact = fraction(s, t);
    const LaneVector carry = sign_of(exact.low); // -1 s'il y a une retenue
    const LaneVector middle = exact.middle - carry;
    return {exact.high - (carry & equal(middle, LaneVector())), middle, exact.low ^ LaneVector(0x8000)};
}
Wide low(LaneVector s, LaneVector t) noexcept { return {LaneVector(), LaneVector(), multiply_high_unsigned(s, t)}; }
Wide middle(LaneVector s, LaneVector t) noexcept { return extend(multiply_high_mixed(s, t), multiply_low(s, t)); }
Wide normal(LaneVector s, LaneVector t) noexcept { return extend(multiply_high_mixed(t, s), multiply_low(s, t)); }
Wide high(LaneVector s, LaneVector t) noexcept { return {multiply_high_signed(s, t), multiply_low(s, t), LaneVector()}; }

Wide add(const VectorState& state, const Wide& term) noexcept {
    const LaneVector sum_low = state.low + term.low;
    const LaneVector carry_low = less_unsigned(sum_low, term.low);
    const LaneVector partial = state.middle + term.middle;
    const LaneVector sum_middle = partial - carry_low;
    // La retenue vient de l'une ou de l'autre des deux additions, jamais des deux.
    const LaneVector carry_middle = less_unsigned(partial, term.middle) | (carry_low & equal(sum_middle, LaneVector()));
    return {state.high + term.high - carry_middle, sum_middle, sum_low};
}

// Ce que l'instruction rend de l'accumulateur.
enum class Result {
    low,             // bits 15 à 0, tels quels
    bounded_middle,  // bits 31 à 16, bornés à un nombre signé
    positive_middle, // les mêmes : zéro sous zéro, 0xFFFF dès 0x8000
    bounded_low,     // bits 15 à 0, tant que les bits hauts ne sont que leur signe
};

template <Result kind>
LaneVector read_result(const Wide& total) noexcept {
    if constexpr (kind == Result::low) return total.low;
    const LaneVector negative = sign_of(total.high);
    const LaneVector fits = equal(total.high, sign_of(total.middle));
    if constexpr (kind == Result::bounded_middle) return choose(fits, total.middle, negative ^ LaneVector(0x7FFF));
    if constexpr (kind == Result::positive_middle) return choose(fits, total.middle, LaneVector(0xFFFF)) & ~negative;
    return choose(fits, total.low, ~negative);
}

template <Product product, Result kind, bool accumulate>
LaneVector multiply(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const Wide total = accumulate ? add(state, product(s, t)) : product(s, t);
    state.high = total.high;
    state.middle = total.middle;
    state.low = total.low;
    return read_result<kind>(total);
}

// Les opérations du décodage MPEG, rares, une voie à la fois : `change` reçoit
// les 48 bits de l'accumulateur et le numéro de la voie, et les rend modifiés.
template <class Change>
void change_lanes(VectorState& state, Change change) noexcept {
    Lanes upper = state.high.lanes(), centre = state.middle.lanes(), lower = state.low.lanes();
    for (unsigned i = 0; i < lane_count; ++i) {
        const std::int64_t total = change(as_signed(upper[i]) * std::int64_t{0x100000000} + centre[i] * std::int64_t{0x10000} + lower[i], i);
        upper[i] = static_cast<std::uint16_t>(total >> 32);
        centre[i] = static_cast<std::uint16_t>(total >> 16);
        lower[i] = static_cast<std::uint16_t>(total);
    }
    state.high = LaneVector(upper);
    state.middle = LaneVector(centre);
    state.low = LaneVector(lower);
}

// Résultat de VMULQ et VMACQ : la moitié, bornée, sans ses quatre bits bas.
constexpr std::uint16_t macroblock_value(std::int64_t total) noexcept {
    return static_cast<std::uint16_t>(std::clamp<std::int64_t>(total >> 17, -32768, 32767) & ~15);
}

// VMULQ : produit arrondi vers zéro à un multiple de 32.
LaneVector multiply_macroblock(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const Lanes left = s.lanes(), right = t.lanes();
    Lanes result;
    change_lanes(state, [&](std::int64_t, unsigned i) {
        const std::int64_t product = as_signed(left[i]) * as_signed(right[i]);
        const std::int64_t total = (product < 0 ? product + 31 : product) * 0x10000;
        result[i] = macroblock_value(total);
        return total;
    });
    return LaneVector(result);
}

// VMACQ : rapproche de zéro d'un demi-pas les valeurs dont le bit 5 est nul.
LaneVector round_macroblock(VectorState& state, LaneVector, LaneVector, VectorCode) noexcept {
    Lanes result;
    change_lanes(state, [&](std::int64_t total, unsigned i) {
        constexpr std::int64_t half_step = 0x20 * 0x10000;
        if ((total & half_step) == 0) total += total < 0 ? half_step : total >= 2 * half_step ? -half_step : 0;
        result[i] = macroblock_value(total);
        return total;
    });
    return LaneVector(result);
}

// VRNDN et VRNDP : ajoutent la voie si l'accumulateur est négatif, ou s'il ne
// l'est pas. Le numéro du premier registre dit où l'ajouter.
template <bool negative>
LaneVector round_accumulator(VectorState& state, LaneVector, LaneVector t, VectorCode code) noexcept {
    const std::int64_t unit = (code.s() & 1U) != 0 ? 0x10000 : 1;
    const Lanes values = t.lanes();
    change_lanes(state, [&](std::int64_t total, unsigned i) { return (total < 0) == negative ? total + as_signed(values[i]) * unit : total; });
    return read_result<Result::bounded_middle>({state.high, state.middle, state.low});
}

} // namespace

const VectorHandlers& find_product(unsigned function) noexcept {
    switch (function) {
    case 0x00: return handlers<multiply<rounded_fraction, Result::bounded_middle, false>>;  // VMULF
    case 0x01: return handlers<multiply<rounded_fraction, Result::positive_middle, false>>; // VMULU
    case 0x02: return handlers<round_accumulator<false>>;                                   // VRNDP
    case 0x03: return handlers<multiply_macroblock>;                                        // VMULQ
    case 0x04: return handlers<multiply<low, Result::low, false>>;                          // VMUDL
    case 0x05: return handlers<multiply<middle, Result::bounded_middle, false>>;            // VMUDM
    case 0x06: return handlers<multiply<normal, Result::low, false>>;                       // VMUDN
    case 0x07: return handlers<multiply<high, Result::bounded_middle, false>>;              // VMUDH
    case 0x08: return handlers<multiply<fraction, Result::bounded_middle, true>>;           // VMACF
    case 0x09: return handlers<multiply<fraction, Result::positive_middle, true>>;          // VMACU
    case 0x0A: return handlers<round_accumulator<true>>;                                    // VRNDN
    case 0x0B: return handlers<round_macroblock>;                                           // VMACQ
    case 0x0C: return handlers<multiply<low, Result::bounded_low, true>>;                   // VMADL
    case 0x0D: return handlers<multiply<middle, Result::bounded_middle, true>>;             // VMADM
    case 0x0E: return handlers<multiply<normal, Result::bounded_low, true>>;                // VMADN
    default: return handlers<multiply<high, Result::bounded_middle, true>>;                 // VMADH
    }
}

} // namespace ravenemu::n64
