#pragma once

#include <algorithm>
#include <cstdint>

// Les couleurs du RDP se calculent sur neuf bits. Lues comme un nombre signé
// ordinaire, elles ne dépasseraient pas 255 ; le RDP préfère laisser déborder
// un peu des deux côtés : de -128 à 383.
namespace ravenemu::n64 {

[[nodiscard]] constexpr std::int32_t centered(std::int32_t value) noexcept { return ((value + 0x80) & 0x1FF) - 0x80; }

[[nodiscard]] constexpr std::int16_t to_byte_color(std::int32_t value) noexcept {
    return static_cast<std::int16_t>(std::clamp(centered(value), 0, 0xFF));
}

} // namespace ravenemu::n64
