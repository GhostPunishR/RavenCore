#pragma once

#include <cstdint>
#include <utility>

// Couleurs et formats des images de la console (GBATEK, « 3DS GPU Texture Format
// numbers »). Une composante courte s'élargit à huit bits en répétant ses bits de
// poids fort, et se raccourcit en les gardant.
namespace ravenemu::n3ds {

struct Color {
    std::uint8_t red{}, green{}, blue{}, alpha{};
    friend constexpr bool operator==(const Color&, const Color&) = default;
};

// Mot 0xAABBVVRR, celui des couleurs constantes du processeur graphique.
[[nodiscard]] constexpr Color color_of(std::uint32_t word) noexcept {
    return {static_cast<std::uint8_t>(word), static_cast<std::uint8_t>(word >> 8U), static_cast<std::uint8_t>(word >> 16U),
            static_cast<std::uint8_t>(word >> 24U)};
}

namespace pixel {

[[nodiscard]] constexpr std::uint8_t from5(std::uint32_t value) noexcept {
    return static_cast<std::uint8_t>((value & 31U) << 3U | (value & 31U) >> 2U);
}
[[nodiscard]] constexpr std::uint8_t from6(std::uint32_t value) noexcept {
    return static_cast<std::uint8_t>((value & 63U) << 2U | (value & 63U) >> 4U);
}
[[nodiscard]] constexpr std::uint8_t from4(std::uint32_t value) noexcept { return static_cast<std::uint8_t>((value & 15U) * 17U); }
[[nodiscard]] constexpr std::uint32_t half(const std::uint8_t* bytes) noexcept { return bytes[0] | std::uint32_t{bytes[1]} << 8U; }
constexpr void put_half(std::uint8_t* bytes, std::uint32_t value) noexcept {
    bytes[0] = static_cast<std::uint8_t>(value);
    bytes[1] = static_cast<std::uint8_t>(value >> 8U);
}

struct Rgba8 {
    static constexpr std::uint32_t size = 4;
    static constexpr Color read(const std::uint8_t* bytes) noexcept { return {bytes[3], bytes[2], bytes[1], bytes[0]}; }
    static constexpr void write(std::uint8_t* bytes, Color color) noexcept {
        bytes[0] = color.alpha;
        bytes[1] = color.blue;
        bytes[2] = color.green;
        bytes[3] = color.red;
    }
};
struct Rgb8 {
    static constexpr std::uint32_t size = 3;
    static constexpr Color read(const std::uint8_t* bytes) noexcept { return {bytes[2], bytes[1], bytes[0], 255}; }
    static constexpr void write(std::uint8_t* bytes, Color color) noexcept {
        bytes[0] = color.blue;
        bytes[1] = color.green;
        bytes[2] = color.red;
    }
};
struct Rgb565 {
    static constexpr std::uint32_t size = 2;
    static constexpr Color read(const std::uint8_t* bytes) noexcept {
        const auto value = half(bytes);
        return {from5(value >> 11U), from6(value >> 5U), from5(value), 255};
    }
    static constexpr void write(std::uint8_t* bytes, Color color) noexcept {
        put_half(bytes, (color.red & 0xf8U) << 8U | (color.green & 0xfcU) << 3U | color.blue >> 3U);
    }
};
struct Rgb5a1 {
    static constexpr std::uint32_t size = 2;
    static constexpr Color read(const std::uint8_t* bytes) noexcept {
        const auto value = half(bytes);
        return {from5(value >> 11U), from5(value >> 6U), from5(value >> 1U), static_cast<std::uint8_t>((value & 1U) * 255U)};
    }
    static constexpr void write(std::uint8_t* bytes, Color color) noexcept {
        put_half(bytes, (color.red & 0xf8U) << 8U | (color.green & 0xf8U) << 3U | (color.blue & 0xf8U) >> 2U | color.alpha >> 7U);
    }
};
struct Rgba4 {
    static constexpr std::uint32_t size = 2;
    static constexpr Color read(const std::uint8_t* bytes) noexcept {
        const auto value = half(bytes);
        return {from4(value >> 12U), from4(value >> 8U), from4(value >> 4U), from4(value)};
    }
    static constexpr void write(std::uint8_t* bytes, Color color) noexcept {
        put_half(bytes, (color.red & 0xf0U) << 8U | (color.green & 0xf0U) << 4U | (color.blue & 0xf0U) | color.alpha >> 4U);
    }
};

// Appelle `function` avec le format que ce numéro désigne pour les écrans et les
// transferts d'image.
template <class Function>
constexpr decltype(auto) with_screen_format(std::uint32_t number, Function&& function) {
    switch (number & 7U) {
    case 0: return std::forward<Function>(function)(Rgba8{});
    case 1: return std::forward<Function>(function)(Rgb8{});
    case 2: return std::forward<Function>(function)(Rgb565{});
    case 3: return std::forward<Function>(function)(Rgb5a1{});
    default: return std::forward<Function>(function)(Rgba4{});
    }
}

} // namespace pixel

} // namespace ravenemu::n3ds
