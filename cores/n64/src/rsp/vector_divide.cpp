#include "rsp/vector_state.hpp"

#include <bit>

// Inverses du RSP (VRCP, VRSQ et leurs moitiés) et VMOV. La console lit une table
// de 512 valeurs dans le circuit ; RavenCore la calcule d'après sa définition :
// 1/x et 1/√x pour x entre 1 et 2 (ou 4), 16 bits après la virgule.
namespace ravenemu::n64 {
namespace {

using Table = std::array<std::uint16_t, 512>;

// Le premier quotient, exactement 1, ne tient pas sur 16 bits : il devient
// 0,1111… comme sur la console.
constexpr std::uint16_t fraction_of(std::uint32_t value) noexcept {
    return static_cast<std::uint16_t>(value >= 0x20000U ? 0xFFFFU : value);
}

constexpr Table make_reciprocals() noexcept {
    constexpr std::uint32_t one = 1U << 26U;
    Table table{};
    for (std::uint32_t i = 0; i < 512; ++i) {
        const std::uint32_t divisor = 512 + i;
        // Tronqué, sauf à moins de 1/256 de la valeur suivante. Deux entrées
        // seulement sont dans ce cas ; la console les arrondit.
        const bool nearly_next = (one % divisor) * 256U >= divisor * 255U;
        table[i] = fraction_of(one / divisor + (nearly_next ? 1U : 0U));
    }
    return table;
}

constexpr std::uint32_t integer_square_root(std::uint64_t value) noexcept {
    std::uint64_t root = 0;
    for (std::uint64_t bit = std::uint64_t{1} << 20U; bit != 0; bit >>= 1U) {
        if ((root | bit) * (root | bit) <= value) root |= bit;
    }
    return static_cast<std::uint32_t>(root);
}

// 1/√x, x de 1 à 2 dans la première moitié et de 2 à 4 dans la seconde.
constexpr Table make_inverse_roots() noexcept {
    Table table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        table[i] = fraction_of(integer_square_root((std::uint64_t{1} << 42U) / (256U + i)));
        table[256 + i] = fraction_of(integer_square_root((std::uint64_t{1} << 42U) / (512U + 2U * i)));
    }
    return table;
}

constexpr Table reciprocals = make_reciprocals();
constexpr Table inverse_roots = make_inverse_roots();

// Inverse d'un nombre de 32 bits, ou de sa racine. L'opposé d'un nombre négatif
// se prend en complément à deux s'il tient sur 16 bits, à un sinon ; celui du
// résultat, toujours à un.
std::uint32_t invert(std::uint32_t input, bool root) noexcept {
    if (input == 0) return 0x7FFFFFFFU;
    if (input == 0xFFFF8000U) return 0xFFFF0000U;
    const bool negative = (input >> 31U) != 0;
    const std::uint32_t magnitude = !negative ? input : input > 0xFFFF8000U ? 0U - input : ~input;
    const auto zeros = static_cast<unsigned>(std::countl_zero(magnitude));
    // Les 9 bits qui suivent le premier bit à un, ou 8 et la parité de l'exposant.
    const std::uint32_t mantissa = static_cast<std::uint32_t>((static_cast<std::uint64_t>(magnitude) << (zeros + 1U)) & 0xFFFFFFFFU);
    const std::uint32_t index = root ? (mantissa >> 24U) | ((zeros & 1U) != 0 ? 0U : 0x100U) : mantissa >> 23U;
    const std::uint32_t value = 0x40000000U | (static_cast<std::uint32_t>(root ? inverse_roots[index] : reciprocals[index]) << 14U);
    const unsigned exponent = 31U - zeros;
    const std::uint32_t result = value >> (root ? exponent / 2U : exponent);
    return negative ? ~result : result;
}

// La voie de t que lit l'instruction, sans la répétition de l'élément ; t entier
// va dans l'accumulateur.
std::uint16_t take_input(VectorState& state, LaneVector t, VectorCode code) noexcept {
    state.low = t;
    return state.registers[code.t()].lanes[code.element() & 7U];
}

// Une seule voie de la destination change ; le numéro de vs la désigne.
LaneVector write_lane(const VectorState& state, VectorCode code, std::uint32_t value) noexcept {
    Lanes lanes = state.registers[code.d()].lanes;
    lanes[code.s() & 7U] = static_cast<std::uint16_t>(value);
    return LaneVector(lanes);
}

// VRCP et VRSQ prennent un nombre de 16 bits ; VRCPL et VRSQL les 16 bits bas
// d'un nombre de 32, si VRCPH ou VRSQH vient d'en donner les hauts.
template <bool root, bool low_half>
LaneVector divide(VectorState& state, LaneVector, LaneVector t, VectorCode code) noexcept {
    const std::uint16_t input = take_input(state, t, code);
    const bool complete = low_half && state.division_input_loaded;
    const std::uint32_t result = invert(
        complete ? (static_cast<std::uint32_t>(state.division_input) << 16U) | input : static_cast<std::uint32_t>(as_signed(input)), root);
    state.division_input_loaded = false;
    state.division_output = static_cast<std::uint16_t>(result >> 16U);
    return write_lane(state, code, result);
}

// VRCPH et VRSQH : rend le haut du résultat précédent, prend le haut du suivant.
LaneVector exchange_high_half(VectorState& state, LaneVector, LaneVector t, VectorCode code) noexcept {
    state.division_input = take_input(state, t, code);
    state.division_input_loaded = true;
    return write_lane(state, code, state.division_output);
}

// VMOV : la voie de même numéro, l'élément appliqué.
LaneVector move_lane(VectorState& state, LaneVector, LaneVector t, VectorCode code) noexcept {
    state.low = t;
    return write_lane(state, code, t.lanes()[code.s() & 7U]);
}

} // namespace

const VectorHandlers& find_division(unsigned function) noexcept {
    switch (function & 7U) {
    case 0: return handlers<divide<false, false>>; // VRCP
    case 1: return handlers<divide<false, true>>;  // VRCPL
    case 3: return handlers<move_lane>;            // VMOV
    case 4: return handlers<divide<true, false>>;  // VRSQ
    case 5: return handlers<divide<true, true>>;   // VRSQL
    case 7: return handlers<leave_unchanged>;      // VNOP
    default: return handlers<exchange_high_half>;  // VRCPH, VRSQH
    }
}

} // namespace ravenemu::n64
