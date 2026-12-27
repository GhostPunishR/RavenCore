#include "rsp/vector_state.hpp"

// Comparaisons, bornes et choix d'une voie parmi deux. Le résultat va aussi dans
// les 16 bits bas de l'accumulateur.
namespace ravenemu::n64 {
namespace {

LaneVector finish(VectorState& state, LaneVector result) noexcept {
    state.low = result;
    state.carry = LaneVector();
    state.not_equal = LaneVector();
    return result;
}

enum class Comparison { less, equal, different, greater_or_equal };

// VLT, VEQ, VNE, VGE. VCO garde la trace d'une soustraction sur les 16 bits
// bas : elle tranche quand les voies, les 16 bits hauts, sont égales.
template <Comparison comparison>
LaneVector compare(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector same = equal(s, t);
    const LaneVector borrowed = state.carry & state.not_equal;
    state.clip = LaneVector();
    switch (comparison) {
    case Comparison::less: state.compare = less_signed(s, t) | (same & borrowed); break;
    case Comparison::greater_or_equal: state.compare = less_signed(t, s) | (same & ~borrowed); break;
    // Ces deux-là rendent toujours la même voie, quel que soit leur drapeau.
    case Comparison::equal: state.compare = same & ~state.not_equal; return finish(state, t);
    case Comparison::different: state.compare = ~same | state.not_equal; return finish(state, s);
    }
    return finish(state, choose(state.compare, s, t));
}

// VMRG choisit d'après VCC, sans comparer.
LaneVector merge(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept { return finish(state, choose(state.compare, s, t)); }

// Signes opposés : s est ramené à la borne basse s'il est dessous ; mêmes signes :
// à t s'il est au-dessus.
LaneVector bound(LaneVector opposite, LaneVector below, LaneVector above, LaneVector s, LaneVector lowest, LaneVector t) noexcept {
    return choose(opposite, choose(below, lowest, s), choose(above, t, s));
}

// VCH : borne s entre -t et t, et prépare VCL pour les 16 bits suivants.
LaneVector clip_high(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector zero;
    const LaneVector opposite = sign_of(s ^ t);
    // s + t si les signes sont opposés, s - t sinon : aucun des deux ne déborde.
    const LaneVector distance = choose(opposite, s + t, s - t);
    const LaneVector minus_one = opposite & equal(distance, LaneVector(0xFFFF));
    state.carry = opposite;
    state.not_equal = ~(equal(distance, zero) | minus_one);
    state.compare = choose(opposite, ~less_signed(zero, distance), sign_of(t));
    state.clip = choose(opposite, sign_of(t), ~sign_of(distance));
    state.extension = minus_one;
    state.low = bound(opposite, state.compare, state.clip, s, zero - t, t);
    return state.low;
}

// VCL : la suite de VCH sur les 16 bits bas, sans signe. Il ne compare que si
// les bits hauts étaient égaux à la borne.
LaneVector clip_low(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector zero;
    const LaneVector opposite = state.carry;
    const LaneVector decided = state.not_equal;
    const LaneVector sum = s + t;
    const LaneVector is_zero = equal(sum, zero);
    const LaneVector no_carry = ~less_unsigned(sum, s);
    const LaneVector below = choose(state.extension, is_zero | no_carry, is_zero & no_carry);
    state.compare = choose(opposite & ~decided, below, state.compare);
    state.clip = choose(opposite | decided, state.clip, ~less_unsigned(s, t));
    state.extension = zero;
    return finish(state, bound(opposite, state.compare, state.clip, s, zero - t, t));
}

// VCR : comme VCH, pour des nombres en complément à un et sur 16 bits seuls.
LaneVector clip_ones_complement(VectorState& state, LaneVector s, LaneVector t, VectorCode) noexcept {
    const LaneVector opposite = sign_of(s ^ t);
    state.compare = choose(opposite, sign_of(s + t), sign_of(t));
    state.clip = choose(opposite, sign_of(t), ~less_signed(s, t));
    state.extension = LaneVector();
    return finish(state, bound(opposite, state.compare, state.clip, s, ~t, t));
}

} // namespace

const VectorHandlers& find_selection(unsigned function) noexcept {
    switch (function & 7U) {
    case 0: return handlers<compare<Comparison::less>>;             // VLT
    case 1: return handlers<compare<Comparison::equal>>;            // VEQ
    case 2: return handlers<compare<Comparison::different>>;        // VNE
    case 3: return handlers<compare<Comparison::greater_or_equal>>; // VGE
    case 4: return handlers<clip_low>;                              // VCL
    case 5: return handlers<clip_high>;                             // VCH
    case 6: return handlers<clip_ones_complement>;                  // VCR
    default: return handlers<merge>;                                // VMRG
    }
}

} // namespace ravenemu::n64
