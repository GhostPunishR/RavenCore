#pragma once

#include "ppu/gpu_registers.hpp"
#include "ppu/raster/fragment_batch.hpp"

#include <array>
#include <cstdint>

// Les six étages qui réunissent la couleur du sommet, l'éclairage et les textures
// (GBATEK, « Texturing registers (Environment) »).
namespace ravenemu::n3ds {

class ColorCombiner {
public:
    // Couleurs offertes à chaque étage, sous le numéro des registres.
    enum Source : std::uint8_t {
        primary = 0, light_primary = 1, light_secondary = 2, texture_0 = 3, texture_3 = 6, buffer = 13, constant = 14, previous = 15,
    };
    using Inputs = std::array<ColorBatch, 7>;  // jusqu'à texture_3

    void configure(const GpuRegisters& registers) noexcept;
    // Un étage dont le résultat sert lit cette source.
    [[nodiscard]] bool uses(std::uint8_t source) const noexcept { return (used_ >> source & 1U) != 0; }
    void combine(const Inputs& inputs, ColorBatch& output) const noexcept;

private:
    enum class Mode : std::uint8_t {
        replace, modulate, add, add_signed, interpolate, subtract, dot3_rgb, dot3_rgba, multiply_add, add_multiply,
    };
    struct Operand {
        std::uint8_t source{};
        std::uint8_t channel{4};  // 0 à 3 : une seule composante partout ; 4 : chacune la sienne
        bool inverted{};
    };
    struct Half {
        Mode mode{};
        std::uint8_t shift{};
        std::array<Operand, 3> operands{};
    };
    struct Stage {
        Half rgb, alpha;
        ColorBatch constant;
        bool keeps_rgb{}, keeps_alpha{};  // l'étage passe dans la réserve
        bool passes{};                    // l'étage ne change rien
        bool whole{};                     // l'alpha suit la règle des trois autres composantes
        bool gray{};                      // ces trois-là sont égales : une seule se calcule
    };
    static constexpr std::size_t stage_count = 6;
    [[nodiscard]] static bool alike(const Half& rgb, const Half& alpha) noexcept;
    void drop_unread() noexcept;
    void find_grays() noexcept;
    // Composantes, un bit pour chacune, que la moitié d'un étage lit dans cette source.
    [[nodiscard]] static std::uint32_t reads(const Half& half, std::uint8_t source, std::uint32_t own) noexcept;
    template <std::size_t Size, class Colors>
    static void calculate(const Half& half, Colors&& source, std::uint8_t* result) noexcept;

    static constexpr std::uint32_t operand_count(Mode mode) noexcept {
        if (mode == Mode::replace) return 1;
        return mode == Mode::interpolate || mode == Mode::multiply_add || mode == Mode::add_multiply ? 3 : 2;
    }

    std::array<Stage, stage_count> stages_{};
    ColorBatch reserve_;
    std::uint32_t used_{};
};

} // namespace ravenemu::n3ds
