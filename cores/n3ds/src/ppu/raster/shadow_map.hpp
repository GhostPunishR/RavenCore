#pragma once

#include "ppu/gpu_registers.hpp"
#include "ppu/pixel_format.hpp"
#include "ppu/raster/fragment_batch.hpp"

#include <cstdint>
#include <span>

// Carte d'ombre : pour chaque direction d'une lumière, la profondeur du premier obstacle
// et la part de lumière qui reste au bord de son ombre. La console la dessine à la place
// d'une image, puis l'unité de texture 0 la relit (notes de fincs sur le PICA200).
namespace ravenemu::n3ds {

struct ShadowTexel {
    static constexpr std::uint32_t farthest = 0xff'ffff;

    std::uint32_t depth{};  // de 0, contre la lumière, à `farthest`
    std::uint8_t light{};   // 0 : ombre pleine ; 255 : aucune

    // Rangé comme une couleur RGBA8, la profondeur commençant par ses bits forts.
    [[nodiscard]] static constexpr ShadowTexel of(Color color) noexcept {
        return {std::uint32_t{color.alpha} << 16U | std::uint32_t{color.blue} << 8U | color.green, color.red};
    }
    [[nodiscard]] constexpr Color color() const noexcept {
        return {light, static_cast<std::uint8_t>(depth), static_cast<std::uint8_t>(depth >> 8U), static_cast<std::uint8_t>(depth >> 16U)};
    }
    // Lumière reçue à cette profondeur : rien derrière l'obstacle.
    [[nodiscard]] constexpr std::uint8_t light_at(std::uint32_t place) const noexcept { return place > depth ? std::uint8_t{0} : light; }

    // Profondeur de 0 à 1 ; un nombre invalide vaut 0.
    [[nodiscard]] static constexpr std::uint32_t depth_of(float value) noexcept {
        return static_cast<std::uint32_t>(static_cast<double>(value > 0.0F ? (value < 1.0F ? value : 1.0F) : 0.0F) * farthest);
    }
};

// Tracé dans une carte d'ombre. Ni mélange, ni masque : seul compte le vert du pixel.
class ShadowDrawing {
public:
    void configure(const GpuRegisters& registers) noexcept;
    void write(const FragmentBatch& batch, FragmentMask alive, const ColorBatch& colors, std::span<std::uint8_t> map) const noexcept;

private:
    [[nodiscard]] std::uint8_t penumbra(std::uint8_t light, std::uint32_t place, const ShadowTexel& texel) const noexcept;

    float sum_{};       // échelle et décalage de la pénombre, ajoutés
    float opposite_{};  // échelle, de signe contraire
};

} // namespace ravenemu::n3ds
