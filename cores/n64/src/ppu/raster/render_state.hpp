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

    template <class Archive>
    void serialize(Archive& archive) { archive(red, green, blue, alpha); }
};

// Zone où l'on peut tracer, en quarts de point.
struct Scissor {
    std::int32_t left = 0, top = 0, right = 0, bottom = 0;
    bool one_field = false; // une ligne sur deux seulement
    bool odd_field = false;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(left, top, right, bottom, one_field, odd_field);
        const auto coded = [](std::int32_t edge) { return edge >= 0 && edge <= 0xFFF; };
        archive.require(coded(left) && coded(top) && coded(right) && coded(bottom));
    }
};

struct ChromaKey {
    std::array<std::uint16_t, 3> width{};
    std::array<std::uint8_t, 3> center{};
    std::array<std::uint8_t, 3> scale{};

    template <class Archive>
    void serialize(Archive& archive) {
        archive(width, center, scale);
        archive.require(width[0] <= 0xFFF && width[1] <= 0xFFF && width[2] <= 0xFFF);
    }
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

    template <class Archive>
    void serialize(Archive& archive) {
        archive(modes, combine, tiles, texture_image, color_image, depth_image, scissor, fill_color, fog_color, blend_color, primitive_color);
        archive(environment_color, primitive_level, minimum_level, primitive_depth, primitive_depth_step, key, convert);
        archive.require((color_image.address & 7U) == 0 && depth_image <= 0x00FFFFFFU && minimum_level <= 31);
        for (const auto factor : convert) archive.require(factor >= -511 && factor <= 511);
    }
};

} // namespace ravenemu::n64
