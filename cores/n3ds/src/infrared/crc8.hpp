#pragma once

#include <cstdint>
#include <span>

// Somme de contrôle des messages infrarouges : CRC-8-CCITT, x⁸ + x² + x + 1.
namespace ravenemu::n3ds {

[[nodiscard]] constexpr std::uint8_t crc8(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t sum = 0;
    for (const auto byte : bytes) {
        sum ^= byte;
        for (int bit = 0; bit < 8; ++bit) sum = (sum << 1U ^ ((sum & 0x80U) != 0 ? 0x07U : 0U)) & 0xffU;
    }
    return static_cast<std::uint8_t>(sum);
}

} // namespace ravenemu::n3ds
