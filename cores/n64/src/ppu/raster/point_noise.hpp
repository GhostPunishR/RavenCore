#pragma once

#include <cstdint>

// Le bruit du combineur et du mélangeur. Comment la console tire le sien n'est
// pas documenté ; ici chaque point a une valeur à lui, d'après sa place et le
// numéro de la figure, pour que l'ordre des points ne compte pas.
namespace ravenemu::n64 {

class PointNoise {
public:
    void next_primitive() noexcept {
        seed_ ^= seed_ << 13U;
        seed_ ^= seed_ >> 17U;
        seed_ ^= seed_ << 5U;
    }

    [[nodiscard]] std::uint32_t at(std::uint32_t pixel) const noexcept {
        std::uint32_t mixed = (pixel ^ seed_) * 0x9E3779B1U;
        mixed = (mixed ^ (mixed >> 15U)) * 0x85EBCA77U;
        return mixed ^ (mixed >> 16U);
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(seed_); }

private:
    std::uint32_t seed_ = 0x9E3779B9U;
};

// La part de chaque usage dans les bits d'une valeur.
struct NoiseBits {
    [[nodiscard]] static constexpr std::uint32_t color(std::uint32_t noise) noexcept { return (noise & 0xE0U) | 0x10U; } // entrée du combineur
    [[nodiscard]] static constexpr std::uint32_t alpha_threshold(std::uint32_t noise) noexcept { return (noise >> 8U) & 0xFFU; }
    [[nodiscard]] static constexpr std::uint32_t color_dither(std::uint32_t noise) noexcept { return (noise >> 16U) & 7U; }
    [[nodiscard]] static constexpr std::uint32_t alpha_dither(std::uint32_t noise) noexcept { return (noise >> 19U) & 7U; }
};

} // namespace ravenemu::n64
