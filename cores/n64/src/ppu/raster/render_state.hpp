#pragma once

#include "ppu/raster/render_modes.hpp"
#include "ppu/raster/tile.hpp"

#include <array>
#include <cstdint>

// Tout ce que les commandes SET_* laissent en place pour les tracés suivants.
namespace ravenemu::n64 {

struct RenderColor {
    std::uint8_t red = 0, green = 0, blue = 0, alpha = 0;

    [[nodiscard]] static constexpr RenderColor from(std::uint32_t word) noexcept {
        return {static_cast<std::uint8_t>(word >> 24U), static_cast<std::uint8_t>(word >> 16U), static_cast<std::uint8_t>(word >> 8U),
                static_cast<std::uint8_t>(word)};
    }
};

// Zone où l'on peut tracer, en quarts de point.
struct Scissor {
    std::int32_t left = 0, top = 0, right = 0, bottom = 0;
    bool one_field = false; // une ligne sur deux seulement
    bool odd_field = false;
};

struct ChromaKey {
    std::array<std::uint16_t, 3> width{};
    std::array<std::uint8_t, 3> center{};
    std::array<std::uint8_t, 3> scale{};
};

struct RenderState {
    RenderModes modes;
    std::array<CombineCycle, 2> combine{};
    std::array<Tile, 8> tiles{};
    ImageDescriptor texture_image;
    ImageDescriptor color_image;
    std::uint32_t depth_image = 0;
    Scissor scissor;
    std::uint32_t fill_color = 0;
    RenderColor fog_color;
    RenderColor blend_color;
    RenderColor primitive_color;
    RenderColor environment_color;
    std::uint8_t primitive_level = 0; // fraction de niveau de détail fixée
    std::uint8_t minimum_level = 0;
    std::uint16_t primitive_depth = 0;
    std::uint16_t primitive_depth_step = 0;
    ChromaKey key;
    // K0 à K5. Les quatre premiers, facteurs de la conversion YUV, sont gardés
    // sous la forme 2K + 1 que le RDP multiplie, en 1/256.
    std::array<std::int16_t, 6> convert{};
};

} // namespace ravenemu::n64
