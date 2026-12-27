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

class DrawingForecast {
public:
    // Prend en compte la commande suivante et rend sa durée estimée, en cycles
    // du RCP.
    std::uint32_t follow(CommandWords command) noexcept;
    // Les zones que touche cette commande.
    [[nodiscard]] std::span<const MemoryArea> areas() const noexcept { return {areas_.data(), area_count_}; }

    // Repart de réglages déjà en place.
    void restart(const RenderState& state) noexcept { state_ = state; }

private:
    std::uint32_t follow_drawing(CommandWords command) noexcept;
    void follow_load(std::uint64_t word) noexcept;
    [[nodiscard]] std::uint32_t drawing_time(std::uint32_t points) const noexcept;
    void add(std::uint32_t address, std::uint32_t bytes, bool written) noexcept { areas_[area_count_++] = {address, bytes, written}; }

    RenderState state_;
    std::array<MemoryArea, 2> areas_{};
    std::size_t area_count_ = 0;
};

} // namespace ravenemu::n64
