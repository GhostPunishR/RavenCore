#pragma once

#include <bit>
#include <cstdint>

// Flottants courts du processeur graphique (GBATEK, « Data Types »), étendus au
// format de 32 bits. Ils n'ont pas de nombres dénormalisés : ceux-ci valent zéro.
namespace ravenemu::n3ds {

template <unsigned ExponentBits, unsigned FractionBits>
[[nodiscard]] constexpr float small_float(std::uint32_t bits) noexcept {
    constexpr auto largest = (1U << ExponentBits) - 1U;
    const auto sign = (bits >> (ExponentBits + FractionBits) & 1U) << 31U;
    const auto exponent = bits >> FractionBits & largest;
    const auto fraction = (bits & ((1U << FractionBits) - 1U)) << (23U - FractionBits);
    if (exponent == 0) return 0.0F;
    if (exponent == largest) return std::bit_cast<float>(sign | 0x7f80'0000U | fraction);
    return std::bit_cast<float>(sign | (exponent + 127U - largest / 2U) << 23U | fraction);
}

[[nodiscard]] constexpr float float16(std::uint32_t bits) noexcept { return small_float<5, 10>(bits); }
[[nodiscard]] constexpr float float20(std::uint32_t bits) noexcept { return small_float<7, 12>(bits); }
[[nodiscard]] constexpr float float24(std::uint32_t bits) noexcept { return small_float<7, 16>(bits); }

} // namespace ravenemu::n3ds
