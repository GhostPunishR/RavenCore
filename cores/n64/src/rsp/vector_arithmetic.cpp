#include "rsp/vector_state.hpp"

// Additions, logique et lecture de l'accumulateur. Toutes laissent leur
// résultat, avant bornage, dans les 16 bits bas de l'accumulateur.
namespace ravenemu::n64 {
namespace {

// VADD et VSUB prennent la retenue de VCO, puis l'effacent.
template <bool minus>
LaneVector add(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    // Une retenue levée vaut -1. Une soustraction ajoute l'inverse bit à bit,
    // donc -t - 1, et rend ce 1 quand il n'y a pas d'emprunt.
    const LaneVector added = minus ? ~t : t;
    const LaneVector sum = s + added - (minus ? ~state.carry : state.carry);
    // Débordement : deux nombres de même signe, une somme de l'autre.
    const LaneVector overflow = sign_of(~(s ^ added) & (s ^ sum));
    state.carry = LaneVector();
    state.not_equal = LaneVector();
    state.low = sum;
    return choose(overflow, sign_of(s) ^ LaneVector(0x7FFF), sum);
}

// VABS : t avec le signe de s. Seul l'opposé de -32768 est borné.
LaneVector apply_sign(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector negative = sign_of(s);
    const LaneVector value = ((t ^ negative) - negative) & ~equal(s, LaneVector());
    state.low = value;
    return value + (negative & equal(value, LaneVector(0x8000)));
}

// VADDC et VSUBC : sur 16 bits, sans borne ; la retenue va dans VCO.
template <bool minus>
LaneVector add_with_carry(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector sum = minus ? s - t : s + t;
    state.carry = minus ? less_unsigned(s, t) : less_unsigned(sum, s);
    state.not_equal = minus ? ~equal(s, t) : LaneVector();
    state.low = sum;
    return sum;
}

enum class Logic { conjunction, disjunction, difference };

// VAND, VOR, VXOR et leurs inverses.
template <Logic logic, bool inverted>
LaneVector combine(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector value = logic == Logic::conjunction ? s & t : logic == Logic::disjunction ? s | t : s ^ t;
    state.low = inverted ? ~value : value;
    return state.low;
}

// VSAR : un tiers de l'accumulateur, sans rien changer.
LaneVector read_part(VectorState& state, LaneVector, LaneVector, VectorCode code) noexcept {
    switch (code.element()) {
    case 8: return state.high;
    case 9: return state.middle;
    case 10: return state.low;
    default: return LaneVector();
    }
}

// Codes sans opération : la somme va dans l'accumulateur, zéro dans le registre.
LaneVector add_unused(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    state.low = s + t;
    return LaneVector();
}

} // namespace

const VectorHandlers& find_arithmetic(unsigned function) noexcept {
    switch (function) {
    case 0x10: return handlers<add<false>>;                          // VADD
    case 0x11: return handlers<add<true>>;                           // VSUB
    case 0x13: return handlers<apply_sign>;                          // VABS
    case 0x14: return handlers<add_with_carry<false>>;               // VADDC
    case 0x15: return handlers<add_with_carry<true>>;                // VSUBC
    case 0x1D: return handlers<read_part>;                           // VSAR
    case 0x28: return handlers<combine<Logic::conjunction, false>>;  // VAND
    case 0x29: return handlers<combine<Logic::conjunction, true>>;   // VNAND
    case 0x2A: return handlers<combine<Logic::disjunction, false>>;  // VOR
    case 0x2B: return handlers<combine<Logic::disjunction, true>>;   // VNOR
    case 0x2C: return handlers<combine<Logic::difference, false>>;   // VXOR
    case 0x2D: return handlers<combine<Logic::difference, true>>;    // VNXOR
    case 0x3F: return handlers<leave_unchanged>;                     // VNULL
    default: return handlers<add_unused>;
    }
}

} // namespace ravenemu::n64
