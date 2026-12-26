#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>

// La Nintendo 64 est gros-boutiste. Ses mémoires sont gardées ici octet pour
// octet dans l'ordre de la console : un DMA est une simple copie, et seule une
// lecture par le processeur remet les octets dans l'ordre de l'hôte.
namespace ravenemu::n64 {

template <std::unsigned_integral T>
[[nodiscard]] constexpr T swap_bytes(T value) noexcept {
    if constexpr (sizeof(T) == 1) {
        return value;
    } else if constexpr (sizeof(T) == 2) {
        return static_cast<T>((value << 8U) | (value >> 8U));
    } else if constexpr (sizeof(T) == 4) {
        return static_cast<T>((value << 24U) | ((value & 0xFF00U) << 8U) | ((value >> 8U) & 0xFF00U) | (value >> 24U));
    } else {
        const auto low = swap_bytes(static_cast<std::uint32_t>(value));
        const auto high = swap_bytes(static_cast<std::uint32_t>(value >> 32U));
        return (static_cast<T>(low) << 32U) | high;
    }
}

template <std::unsigned_integral T>
[[nodiscard]] inline T load_big_endian(const std::uint8_t* bytes) noexcept {
    T value;
    std::memcpy(&value, bytes, sizeof(T));
    if constexpr (std::endian::native == std::endian::little) value = swap_bytes(value);
    return value;
}

template <std::unsigned_integral T>
inline void store_big_endian(std::uint8_t* bytes, T value) noexcept {
    if constexpr (std::endian::native == std::endian::little) value = swap_bytes(value);
    std::memcpy(bytes, &value, sizeof(T));
}

} // namespace ravenemu::n64
