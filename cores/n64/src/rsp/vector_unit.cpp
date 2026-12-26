#include "rsp/vector_unit.hpp"

namespace ravenemu::n64 {
namespace {

using Operations = std::array<VectorOperation, 64>;

Operations make_operations() noexcept {
    Operations operations{};
    for (unsigned function = 0; function < operations.size(); ++function) {
        const unsigned family = function >> 3U;
        operations[function] = family < 2    ? find_product(function)
                               : family == 4 ? find_selection(function)
                               : family == 6 ? find_division(function)
                                             : find_arithmetic(function);
    }
    return operations;
}

const Operations operations = make_operations();

LaneVector apply_element(const Lanes& source, unsigned element) noexcept {
    if (element >= 8) return LaneVector(source[element & 7U]);
    const LaneVector whole(source);
    switch (element) {
    case 2: return whole.repeat<2>();
    case 3: return whole.repeat<3>();
    case 4: return whole.repeat<4>();
    case 5: return whole.repeat<5>();
    case 6: return whole.repeat<6>();
    case 7: return whole.repeat<7>();
    default: return whole;
    }
}

// Les drapeaux d'un registre : un bit par voie, sur un octet.
std::uint32_t pack(LaneVector flags) noexcept {
    const Lanes lanes = flags.lanes();
    std::uint32_t bits = 0;
    for (unsigned i = 0; i < lane_count; ++i) bits |= (lanes[i] & 1U) << i;
    return bits;
}
LaneVector unpack(std::uint32_t bits) noexcept {
    Lanes lanes;
    for (unsigned i = 0; i < lane_count; ++i) lanes[i] = ((bits >> i) & 1U) != 0 ? 0xFFFF : 0;
    return LaneVector(lanes);
}

constexpr std::uint32_t sign_extend(std::uint32_t half) noexcept {
    return static_cast<std::uint32_t>(as_signed(static_cast<std::uint16_t>(half)));
}

} // namespace

void VectorUnit::execute(std::uint32_t code) noexcept {
    const VectorCode fields{code};
    const LaneVector s(state_.registers[fields.s()].lanes);
    const LaneVector t = apply_element(state_.registers[fields.t()].lanes, fields.element());
    state_.registers[fields.d()].lanes = operations[fields.function()](state_, s, t, fields).lanes();
}

std::uint32_t VectorUnit::read_element(unsigned index, unsigned byte) const noexcept {
    return sign_extend(state_.registers[index].half(byte));
}

void VectorUnit::write_element(unsigned index, unsigned byte, std::uint32_t value) noexcept {
    // Le second octet est perdu s'il tombe après la fin du registre.
    auto& target = state_.registers[index];
    target.set_byte(byte, static_cast<std::uint8_t>(value >> 8U));
    if (byte < 15) target.set_byte(byte + 1U, static_cast<std::uint8_t>(value));
}

std::uint32_t VectorUnit::read_flags(unsigned index) const noexcept {
    switch (index & 3U) {
    case 0: return sign_extend(pack(state_.carry) | (pack(state_.not_equal) << 8U));
    case 1: return sign_extend(pack(state_.compare) | (pack(state_.clip) << 8U));
    default: return pack(state_.extension);
    }
}

void VectorUnit::write_flags(unsigned index, std::uint32_t value) noexcept {
    switch (index & 3U) {
    case 0:
        state_.carry = unpack(value);
        state_.not_equal = unpack(value >> 8U);
        break;
    case 1:
        state_.compare = unpack(value);
        state_.clip = unpack(value >> 8U);
        break;
    default: state_.extension = unpack(value); break;
    }
}

} // namespace ravenemu::n64
