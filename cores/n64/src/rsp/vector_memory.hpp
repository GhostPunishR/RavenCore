#pragma once

#include "rsp/vector_unit.hpp"
#include "support/big_endian.hpp"

#include <algorithm>

// Lectures et écritures vectorielles (LWC2, SWC2). Une adresse n'a pas besoin
// d'être alignée ; après le dernier octet de la DMEM vient le premier. Il y a une
// fonction par sorte d'accès, que ScalarUnit choisit en décodant le programme.
namespace ravenemu::n64 {
namespace vector_memory {

using Data = VectorUnit::Data;

enum Access : unsigned { byte = 0, half, word, double_word, quad, rest, packed, unsigned_packed, half_packed, quarter_packed, wrapped, transposed };

constexpr std::uint32_t address_mask = VectorUnit::data_size - 1U;

inline std::uint8_t& at(Data data, std::uint32_t address) noexcept { return data[address & address_mask]; }

struct Operands {
    unsigned index;
    unsigned element;
    std::uint32_t address;
};

template <unsigned access>
Operands decode(std::uint32_t code, std::uint32_t base) noexcept {
    // Décalage signé de 7 bits, compté dans la taille de l'accès.
    constexpr std::array<std::uint8_t, 12> scale{0, 1, 2, 3, 4, 4, 3, 3, 4, 4, 4, 4};
    const auto offset = static_cast<std::uint32_t>(static_cast<std::int32_t>((code & 0x7FU) ^ 0x40U) - 0x40);
    return {(code >> 16U) & 31U, (code >> 7U) & 15U, base + (offset << scale[access])};
}

// Lit `count` octets de suite à partir de l'octet `first` du registre ; ceux
// qui le dépassent ne sont pas lus. Deux par deux dès que c'est possible.
inline void load_bytes(VectorRegister& target, unsigned first, Data data, std::uint32_t address, unsigned count) noexcept {
    count = std::min(count, 16U - std::min(first, 16U));
    address &= address_mask;
    unsigned done = 0;
    if ((first & 1U) == 0 && address + count <= VectorUnit::data_size) {
        for (; done + 2U <= count; done += 2) target.lanes[(first + done) >> 1U] = load_big_endian<std::uint16_t>(data.data() + address + done);
    }
    for (; done < count; ++done) target.set_byte(first + done, at(data, address + done));
}

// À l'inverse des lectures, l'écriture reprend au début du registre.
inline void store_bytes(const VectorRegister& source, unsigned first, Data data, std::uint32_t address, unsigned count) noexcept {
    address &= address_mask;
    unsigned done = 0;
    if ((first & 1U) == 0 && address + count <= VectorUnit::data_size) {
        for (; done + 2U <= count; done += 2) store_big_endian(data.data() + address + done, source.lanes[((first + done) >> 1U) & 7U]);
    }
    for (; done < count; ++done) at(data, address + done) = source.byte((first + done) & 15U);
}

// Les accès de taille fixe : le plus souvent, des voies entières.
template <unsigned count>
void load_fixed(VectorRegister& target, unsigned first, Data data, std::uint32_t address) noexcept {
    const std::uint32_t start = address & address_mask;
    if ((first & 1U) != 0 || first + count > 16U || start + count > VectorUnit::data_size) return load_bytes(target, first, data, address, count);
    for (unsigned i = 0; i < count / 2U; ++i) target.lanes[first / 2U + i] = load_big_endian<std::uint16_t>(data.data() + start + i * 2U);
}
template <unsigned count>
void store_fixed(const VectorRegister& source, unsigned first, Data data, std::uint32_t address) noexcept {
    const std::uint32_t start = address & address_mask;
    if ((first & 1U) != 0 || first + count > 16U || start + count > VectorUnit::data_size) return store_bytes(source, first, data, address, count);
    for (unsigned i = 0; i < count / 2U; ++i) store_big_endian(data.data() + start + i * 2U, source.lanes[first / 2U + i]);
}

// LPV, LUV et LHV : un octet par voie, un sur `step`, dans les 16 octets qui
// suivent l'adresse alignée sur 8.
template <unsigned shift, unsigned step>
void load_packed(VectorRegister& target, unsigned element, std::uint32_t address, Data data) noexcept {
    const std::uint32_t start = address & address_mask;
    if (step == 1 && element == 0 && start + lane_count <= VectorUnit::data_size) {
        const std::uint8_t* from = data.data() + start;
        for (unsigned i = 0; i < lane_count; ++i) target.lanes[i] = static_cast<std::uint16_t>(static_cast<std::uint32_t>(from[i]) << shift);
        return;
    }
    for (unsigned i = 0; i < lane_count; ++i) {
        const std::uint32_t value = at(data, (address & ~7U) + (((address & 7U) + i * step - element) & 15U));
        target.lanes[i] = static_cast<std::uint16_t>(value << shift);
    }
}

// LFV : un octet sur quatre, dans la moitié du registre que désigne l'élément.
inline void load_quarters(VectorRegister& target, unsigned element, std::uint32_t address, Data data) noexcept {
    const std::uint32_t start = address & 7U;
    const std::array<std::uint32_t, lane_count> from{start + element,       start + 4U - element, start + 8U - element, start + 12U - element,
                                                     start + 8U - element, start + 12U - element, start - element,      start + 4U - element};
    VectorRegister whole;
    for (unsigned i = 0; i < lane_count; ++i) {
        const std::uint32_t value = at(data, (address & ~7U) + (from[i] & 15U));
        whole.lanes[i] = static_cast<std::uint16_t>(value << 7U);
    }
    for (unsigned i = element; i < std::min(element + 8U, 16U); ++i) target.set_byte(i, whole.byte(i));
}

// LTV : une voie dans chacun des huit registres d'un groupe, en diagonale.
inline void load_transposed(VectorState& state, unsigned index, unsigned element, std::uint32_t address, Data data) noexcept {
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned target = (index & 24U) | (((element >> 1U) + (i >> 1U)) & 7U);
        state.registers[target].set_byte(i, at(data, (address & ~7U) + (((address & 8U) + element + i) & 15U)));
    }
}

// SPV et SUV : huit octets, un par voie. Passé la voie 7, l'un prend le format
// de l'autre.
template <bool unsigned_first>
void store_packed(const VectorRegister& source, unsigned element, std::uint32_t address, Data data) noexcept {
    for (unsigned i = 0; i < lane_count; ++i) {
        const unsigned lane = element + i;
        const bool as_unsigned = unsigned_first != ((lane & 8U) != 0);
        at(data, address + i) = static_cast<std::uint8_t>(source.lanes[lane & 7U] >> (as_unsigned ? 7U : 8U));
    }
}

// SHV : un octet sur deux.
inline void store_halves(const VectorRegister& source, unsigned element, std::uint32_t address, Data data) noexcept {
    for (unsigned i = 0; i < 16; i += 2) {
        at(data, (address & ~7U) + (((address & 7U) + i) & 15U)) = static_cast<std::uint8_t>(source.half((element + i) & 15U) >> 7U);
    }
}

// SFV : quatre voies de suite dans une moitié du registre, un octet sur quatre.
// L'élément désigne la première ; ceux qui n'en désignent pas écrivent zéro.
inline void store_quarters(const VectorRegister& source, unsigned element, std::uint32_t address, Data data) noexcept {
    constexpr std::uint8_t none = 0xFF;
    constexpr std::array<std::uint8_t, 16> first_lane{0, 6, none, none, 1, 7, none, none, 4, none, none, 3, 5, none, none, 0};
    const unsigned first = first_lane[element];
    for (unsigned i = 0; i < 4; ++i) {
        const std::uint32_t value = first == none ? 0U : source.lanes[(first & 4U) | ((first + i) & 3U)];
        at(data, (address & ~7U) + (((address & 7U) + i * 4U) & 15U)) = static_cast<std::uint8_t>(value >> 7U);
    }
}

// SWV : les 16 octets, en tournant à partir de l'adresse.
inline void store_wrapped(const VectorRegister& source, unsigned element, std::uint32_t address, Data data) noexcept {
    for (unsigned i = 0; i < 16; ++i) at(data, (address & ~7U) + (((address & 7U) + i) & 15U)) = source.byte((element + i) & 15U);
}

// STV : l'inverse de LTV.
inline void store_transposed(const VectorState& state, unsigned index, unsigned element, std::uint32_t address, Data data) noexcept {
    const std::uint32_t half_row = address & 8U;
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned source = (index & 24U) | (((i >> 1U) + (element >> 1U) - (half_row >> 1U)) & 7U);
        at(data, (address & ~7U) + ((address + i) & 15U)) = state.registers[source].byte((i + half_row) & 15U);
    }
}

} // namespace vector_memory

template <unsigned access>
void VectorUnit::load(std::uint32_t code, std::uint32_t base, Data data) noexcept {
    using namespace vector_memory;
    const auto [index, element, address] = decode<access>(code, base);
    auto& target = state_.registers[index];
    if constexpr (access == byte) target.set_byte(element, at(data, address));
    else if constexpr (access == half) load_fixed<2>(target, element, data, address);
    else if constexpr (access == word) load_fixed<4>(target, element, data, address);
    else if constexpr (access == double_word) load_fixed<8>(target, element, data, address);
    else if constexpr (access == quad) { // jusqu'à la fin de la rangée
        if (element == 0 && (address & 15U) == 0) target.lanes = LaneVector::read(&at(data, address)).lanes();
        else load_bytes(target, element, data, address, 16U - (address & 15U));
    } else if constexpr (access == rest) load_bytes(target, element + 16U - (address & 15U), data, address & ~15U, address & 15U); // depuis son début
    else if constexpr (access == packed) load_packed<8, 1>(target, element, address, data);
    else if constexpr (access == unsigned_packed) load_packed<7, 1>(target, element, address, data);
    else if constexpr (access == half_packed) load_packed<7, 2>(target, element, address, data);
    else if constexpr (access == quarter_packed) load_quarters(target, element, address, data);
    else if constexpr (access == transposed) load_transposed(state_, index, element, address, data);
    // LWV n'existe pas.
}

template <unsigned access>
void VectorUnit::store(std::uint32_t code, std::uint32_t base, Data data) const noexcept {
    using namespace vector_memory;
    const auto [index, element, address] = decode<access>(code, base);
    const auto& source = state_.registers[index];
    if constexpr (access == byte) at(data, address) = source.byte(element);
    else if constexpr (access == half) store_fixed<2>(source, element, data, address);
    else if constexpr (access == word) store_fixed<4>(source, element, data, address);
    else if constexpr (access == double_word) store_fixed<8>(source, element, data, address);
    else if constexpr (access == quad) {
        if (element == 0 && (address & 15U) == 0) LaneVector(source.lanes).write(&at(data, address));
        else store_bytes(source, element, data, address, 16U - (address & 15U));
    } else if constexpr (access == rest) store_bytes(source, element + 16U - (address & 15U), data, address & ~15U, address & 15U);
    else if constexpr (access == packed) store_packed<false>(source, element, address, data);
    else if constexpr (access == unsigned_packed) store_packed<true>(source, element, address, data);
    else if constexpr (access == half_packed) store_halves(source, element, address, data);
    else if constexpr (access == quarter_packed) store_quarters(source, element, address, data);
    else if constexpr (access == wrapped) store_wrapped(source, element, address, data);
    else store_transposed(state_, index, element, address, data);
}

} // namespace ravenemu::n64
