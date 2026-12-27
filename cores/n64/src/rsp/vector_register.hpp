#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Un registre vectoriel du RSP : huit voies de 16 bits. L'octet 0 est l'octet
// de poids fort de la voie 0, comme en mémoire.
namespace ravenemu::n64 {

inline constexpr std::size_t lane_count = 8;
using Lanes = std::array<std::uint16_t, lane_count>;

struct VectorRegister {
    Lanes lanes{};

    [[nodiscard]] std::uint8_t byte(unsigned index) const noexcept {
        const std::uint32_t lane = lanes[(index >> 1U) & 7U];
        return static_cast<std::uint8_t>((index & 1U) != 0 ? lane : lane >> 8U);
    }
    void set_byte(unsigned index, std::uint8_t value) noexcept {
        auto& lane = lanes[(index >> 1U) & 7U];
        const std::uint32_t byte = value;
        lane = static_cast<std::uint16_t>((index & 1U) != 0 ? (lane & 0xFF00U) | byte : (lane & 0x00FFU) | (byte << 8U));
    }
    // Deux octets de suite ; après le dernier vient le premier.
    [[nodiscard]] std::uint16_t half(unsigned index) const noexcept {
        return static_cast<std::uint16_t>((static_cast<std::uint32_t>(byte(index)) << 8U) | byte(index + 1U));
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(lanes); }
};

[[nodiscard]] constexpr std::int32_t as_signed(std::uint16_t lane) noexcept { return static_cast<std::int16_t>(lane); }

// Voies du second opérande selon le champ « élément » d'une instruction :
// toutes, une sur deux répétée, une sur quatre répétée, ou une seule partout.
[[nodiscard]] constexpr unsigned selected_lane(unsigned element, unsigned lane) noexcept {
    if (element < 2) return lane;
    if (element < 4) return (lane & 6U) | (element & 1U);
    if (element < 8) return (lane & 4U) | (element & 3U);
    return element & 7U;
}

} // namespace ravenemu::n64
