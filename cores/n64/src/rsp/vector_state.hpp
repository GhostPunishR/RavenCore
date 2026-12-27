#pragma once

#include "rsp/lane_vector.hpp"

#include <array>
#include <cstdint>
#include <utility>

// Ce que contient l'unité vectorielle du RSP, et la forme de ses opérations.
namespace ravenemu::n64 {

struct VectorState {
    std::array<VectorRegister, 32> registers{};
    // L'accumulateur, 48 bits par voie, en trois tiers.
    LaneVector high;
    LaneVector middle;
    LaneVector low;
    // Un drapeau par voie : 0 ou 0xFFFF.
    LaneVector carry;     // VCO, octet bas
    LaneVector not_equal; // VCO, octet haut
    LaneVector compare;   // VCC, octet bas
    LaneVector clip;      // VCC, octet haut
    LaneVector extension; // VCE
    // Moitiés hautes du prochain nombre à inverser et du dernier résultat.
    std::uint16_t division_input = 0;
    std::uint16_t division_output = 0;
    bool division_input_loaded = false;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(registers, high, middle, low, carry, not_equal, compare, clip, extension, division_input, division_output, division_input_loaded);
    }
};

// Les champs d'une instruction de calcul : vd = vs op vt[élément].
struct VectorCode {
    std::uint32_t bits;

    [[nodiscard]] unsigned function() const noexcept { return bits & 0x3FU; }
    [[nodiscard]] unsigned element() const noexcept { return (bits >> 21U) & 15U; }
    [[nodiscard]] unsigned t() const noexcept { return (bits >> 16U) & 31U; }
    [[nodiscard]] unsigned s() const noexcept { return (bits >> 11U) & 31U; }
    [[nodiscard]] unsigned d() const noexcept { return (bits >> 6U) & 31U; }
};

// Une opération reçoit ses deux opérandes, l'élément déjà appliqué au second, et
// rend les voies de la destination.
using VectorOperation = LaneVector (*)(VectorState&, LaneVector s, LaneVector t, VectorCode) noexcept;

// L'instruction entière, de ses registres à sa destination. Il y en a une par
// opération et par façon de choisir les voies de vt : le compilateur les y
// fond, plutôt que de les chercher à chaque passage.
using VectorHandler = void (*)(VectorState&, VectorCode) noexcept;
using VectorHandlers = std::array<VectorHandler, 16>; // par élément

inline constexpr unsigned single_lane = 8; // et au-delà : une seule voie, partout

template <VectorOperation operation, unsigned element>
void compute(VectorState& state, VectorCode code) noexcept {
    const LaneVector s(state.registers[code.s()].lanes);
    const Lanes& source = state.registers[code.t()].lanes;
    LaneVector t;
    if constexpr (element == single_lane) t = LaneVector(source[code.element() & 7U]);
    else t = LaneVector(source).template repeat<element>();
    state.registers[code.d()].lanes = operation(state, s, t, code).lanes();
}

template <VectorOperation operation, unsigned... element>
[[nodiscard]] constexpr VectorHandlers each_element(std::integer_sequence<unsigned, element...>) noexcept {
    // Les éléments 0 et 1 gardent tous deux les huit voies.
    return {compute<operation, element == 1 ? 0 : element < single_lane ? element : single_lane>...};
}
template <VectorOperation operation>
inline constexpr VectorHandlers handlers = each_element<operation>(std::make_integer_sequence<unsigned, 16>{});

// Les instructions d'un code de fonction, pour chaque famille.
[[nodiscard]] const VectorHandlers& find_product(unsigned function) noexcept;    // 0x00 à 0x0F
[[nodiscard]] const VectorHandlers& find_arithmetic(unsigned function) noexcept; // 0x10 à 0x1F, 0x28 à 0x2F, 0x38 à 0x3F
[[nodiscard]] const VectorHandlers& find_selection(unsigned function) noexcept;  // 0x20 à 0x27
[[nodiscard]] const VectorHandlers& find_division(unsigned function) noexcept;   // 0x30 à 0x37
// Celle d'une instruction de calcul.
[[nodiscard]] VectorHandler find_handler(VectorCode code) noexcept;

// VNOP et VNULL : la destination garde ses voies.
[[nodiscard]] inline LaneVector leave_unchanged(VectorState& state, LaneVector, LaneVector, VectorCode code) noexcept {
    return LaneVector(state.registers[code.d()].lanes);
}

} // namespace ravenemu::n64
