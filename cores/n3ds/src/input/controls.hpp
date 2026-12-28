#pragma once

#include <cstdint>

// Commandes de la console à un instant donné.
namespace ravenemu::n3ds {

namespace button {
inline constexpr std::uint32_t a = 1U << 0U;
inline constexpr std::uint32_t b = 1U << 1U;
inline constexpr std::uint32_t select = 1U << 2U;
inline constexpr std::uint32_t start = 1U << 3U;
inline constexpr std::uint32_t right = 1U << 4U;
inline constexpr std::uint32_t left = 1U << 5U;
inline constexpr std::uint32_t up = 1U << 6U;
inline constexpr std::uint32_t down = 1U << 7U;
inline constexpr std::uint32_t r = 1U << 8U;
inline constexpr std::uint32_t l = 1U << 9U;
inline constexpr std::uint32_t x = 1U << 10U;
inline constexpr std::uint32_t y = 1U << 11U;
} // namespace button

struct Controls {
    template <class Archive>
    void serialize(Archive& archive) { archive(buttons, stick_x, stick_y, touched, touch_x, touch_y); }

    // Course du stick, dans les unités de la console.
    static constexpr std::int16_t stick_range = 156;

    std::uint32_t buttons{};
    std::int16_t stick_x{};  // vers la droite
    std::int16_t stick_y{};  // vers le haut
    bool touched{};
    std::uint16_t touch_x{};  // sur l'écran du bas, 0 à 319
    std::uint16_t touch_y{};  // 0 à 239
};

} // namespace ravenemu::n3ds
