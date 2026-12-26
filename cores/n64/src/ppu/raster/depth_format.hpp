#pragma once

#include <bit>
#include <cstdint>

// Le tampon de profondeur : 16 bits par point, plus les deux bits cachés.
// La profondeur, 18 bits en 15.3, y tient sur 14 : trois disent combien de
// ses bits de poids fort sont à un, onze gardent la suite. Les quatre
// derniers bits sont le logarithme de la pente de la surface.
namespace ravenemu::n64 {

inline constexpr std::int32_t farthest_depth = 0x3FFFF;

[[nodiscard]] constexpr unsigned depth_shift(unsigned exponent) noexcept { return exponent < 6U ? 6U - exponent : 0U; }

[[nodiscard]] constexpr std::uint32_t compress_depth(std::int32_t depth) noexcept {
    const auto value = static_cast<std::uint32_t>(depth);
    const unsigned leading = static_cast<unsigned>(std::countl_one(value << 14U));
    const unsigned exponent = leading < 7U ? leading : 7U;
    return (exponent << 11U) | ((value >> depth_shift(exponent)) & 0x7FFU);
}

[[nodiscard]] constexpr std::int32_t expand_depth(std::uint32_t compressed) noexcept {
    const unsigned exponent = compressed >> 11U;
    const std::uint32_t base = 0x40000U - (0x40000U >> exponent);
    return static_cast<std::int32_t>(base + ((compressed & 0x7FFU) << depth_shift(exponent)));
}

// La plus petite puissance de deux au-dessus de la pente, en log2 : zéro à
// quinze.
[[nodiscard]] constexpr unsigned depth_step_code(std::uint32_t step) noexcept {
    const auto width = static_cast<unsigned>(std::bit_width(step));
    return width < 15U ? width : 15U;
}

} // namespace ravenemu::n64
