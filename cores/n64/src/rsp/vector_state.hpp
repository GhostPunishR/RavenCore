#pragma once

#include "rsp/lane_vector.hpp"

#include <array>
#include <cstdint>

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

// L'opération d'un code de fonction, pour chaque famille.
[[nodiscard]] VectorOperation find_product(unsigned function) noexcept;    // 0x00 à 0x0F
[[nodiscard]] VectorOperation find_arithmetic(unsigned function) noexcept; // 0x10 à 0x1F, 0x28 à 0x2F, 0x38 à 0x3F
[[nodiscard]] VectorOperation find_selection(unsigned function) noexcept;  // 0x20 à 0x27
[[nodiscard]] VectorOperation find_division(unsigned function) noexcept;   // 0x30 à 0x37

// VNOP et VNULL : la destination garde ses voies.
[[nodiscard]] inline LaneVector leave_unchanged(VectorState& state, LaneVector, LaneVector, VectorCode code) noexcept {
    return LaneVector(state.registers[code.d()].lanes);
}

} // namespace ravenemu::n64
