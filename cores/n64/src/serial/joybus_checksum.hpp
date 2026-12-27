#pragma once

#include <cstdint>
#include <span>

// Les sommes de contrôle du bus des manettes.
namespace ravenemu::n64 {

// Les adresses vont par blocs de 32 octets : leurs cinq bits bas sont libres, et
// portent une somme de contrôle des onze autres.
constexpr std::uint32_t joybus_block_mask = 0xFFE0;

// Reste de la division par x^5 + x^4 + x^2 + 1.
constexpr std::uint32_t joybus_address_checksum(std::uint32_t address) noexcept {
    std::uint32_t remainder = 0;
    for (unsigned bit = 16; bit-- > 5;) {
        const bool divide = ((remainder >> 4U) & 1U) != ((address >> bit) & 1U);
        remainder = ((remainder << 1U) & 0x1FU) ^ (divide ? 0x15U : 0U);
    }
    return remainder;
}

// Le même calcul sur des données, avec x^8 + x^7 + x^2 + 1.
constexpr std::uint8_t joybus_data_checksum(std::span<const std::uint8_t> data) noexcept {
    std::uint32_t remainder = 0;
    for (const auto byte : data) {
        remainder ^= byte;
        for (int bit = 0; bit < 8; ++bit) remainder = ((remainder << 1U) & 0xFFU) ^ ((remainder & 0x80U) != 0 ? 0x85U : 0U);
    }
    return static_cast<std::uint8_t>(remainder);
}

} // namespace ravenemu::n64
