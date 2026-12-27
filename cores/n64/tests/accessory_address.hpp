#pragma once

#include <cstdint>

namespace ravenemu::n64::testing {

// Une adresse d'accessoire avec ses cinq bits de contrôle : la somme des restes
// de chacun de ses bits, calculés à part.
constexpr std::uint32_t with_checksum(std::uint32_t address) {
    constexpr std::uint32_t remainders[]{0x15, 0x1F, 0x0B, 0x16, 0x19, 0x07, 0x0E, 0x1C, 0x0D, 0x1A, 0x01};
    std::uint32_t sum = 0;
    for (unsigned bit = 0; bit < 11; ++bit) sum ^= ((address >> (5U + bit)) & 1U) != 0 ? remainders[bit] : 0U;
    return (address & 0xFFE0U) | sum;
}

} // namespace ravenemu::n64::testing
