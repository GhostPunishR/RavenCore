#pragma once

#include "ppu/raster/command_decoder.hpp"

#include <array>
#include <cstdint>
#include <span>

// Ce qu'une commande du RDP coûtera, avant de l'exécuter : sa durée sur la
// console et les zones de la mémoire centrale qu'elle lira ou écrira. Une zone
// peut être plus grande que nécessaire, jamais plus petite.
namespace ravenemu::n64 {

struct MemoryArea {
    std::uint32_t address = 0; // peut dépasser 16 Mio : l'adresse se replie
    std::uint32_t bytes = 0;
    bool written = false;
};

// Où vont les lignes d'une image et de ses profondeurs.
struct DrawingTarget {
    std::uint32_t color_address = 0;
    std::uint32_t depth_address = 0;
    std::uint32_t width = 0;
    TexelSize size = TexelSize::bits4;
    bool one_field = false;

    [[nodiscard]] bool operator==(const DrawingTarget&) const = default;
};

class DrawingForecast {
public:
    // Prend en compte la commande suivante et rend sa durée estimée, en cycles
    // du RCP.
    std::uint32_t follow(CommandWords command) noexcept;
    // Les zones que touche cette commande ; d'une figure, l'image d'abord.
    [[nodiscard]] std::span<const MemoryArea> areas() const noexcept { return {areas_.data(), area_count_}; }
    [[nodiscard]] bool draws() const noexcept { return draws_; } // une figure
    // Vrai si les lignes de cette figure ne peuvent pas se tracer séparément.
    [[nodiscard]] bool mixes_lines() const noexcept { return mixes_lines_; }
    [[nodiscard]] DrawingTarget target() const noexcept {
        return {state_.color_image.address, state_.depth_image, state_.color_image.width, state_.color_image.size, state_.scissor.one_field};
    }

    // Repart de réglages déjà en place.
    void restart(const RenderState& state) noexcept {
        state_ = state;
        combiner_known_ = false;
    }

private:
    std::uint32_t follow_drawing(CommandWords command) noexcept;
    void follow_load(std::uint64_t word) noexcept;
    [[nodiscard]] bool chains_points() noexcept;
    [[nodiscard]] std::uint32_t drawing_time(std::uint32_t points) const noexcept;
    void add(std::uint32_t address, std::uint32_t bytes, bool written) noexcept { areas_[area_count_++] = {address, bytes, written}; }

    RenderState state_;
    std::array<MemoryArea, 2> areas_{};
    std::size_t area_count_ = 0;
    bool draws_ = false;
    bool mixes_lines_ = false;
    bool chains_points_ = false; // d'après les réglages, si `combiner_known_`
    bool combiner_known_ = false;
};

} // namespace ravenemu::n64
