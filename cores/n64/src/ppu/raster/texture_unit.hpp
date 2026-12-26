#pragma once

#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/render_state.hpp"
#include "ppu/raster/texture_coordinates.hpp"
#include "ppu/raster/texture_memory.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

// L'unité de texture : à partir des coordonnées d'un lot, choisit les niveaux
// de détail, lit et filtre les points, et convertit le YUV.
namespace ravenemu::n64 {

// Ce que le combineur attend de la texture : ce qui n'est pas demandé n'est pas
// calculé.
struct TextureNeeds {
    bool texel0 = false;
    bool texel1 = false;
    bool next_texel0 = false; // la première texture, au point de droite
    bool level_fraction = false;

    [[nodiscard]] constexpr bool any() const noexcept { return texel0 || texel1 || next_texel0 || level_fraction; }
};

// Variations de s, t et w d'un point au suivant, en s15.16.
struct TextureSlopes {
    std::array<std::int32_t, 3> across{};
    std::array<std::int32_t, 3> down{};
};

class TextureUnit {
public:
    TextureUnit(const TextureMemory& memory, const RenderState& state) noexcept : memory_(memory), state_(state) {}

    void begin(TextureNeeds needs, unsigned tile, unsigned highest_level, const TextureSlopes& slopes) noexcept;
    // Remplit les textures du lot et `level_fraction` selon les besoins annoncés.
    void run(FragmentBatch& batch) const noexcept;

private:
    using TileLane = Lane<std::uint8_t>;

    // Les coordonnées de texture à un pas de chaque point.
    void step_coordinates(const FragmentBatch& batch, const std::array<std::int32_t, 3>& slope, TextureCoordinates& out) const noexcept;

    // Rend les niveaux de détail : le descripteur à lire pour chaque texel.
    void select_levels(FragmentBatch& batch, const TextureCoordinates& at, TileLane& first, TileLane& second) const noexcept;
    void sample(const TextureCoordinates& at, unsigned tile, bool filtered, std::size_t count, ColorLanes& out) const noexcept;
    void sample_levels(const TextureCoordinates& at, const TileLane& tiles, bool filtered, std::size_t count, ColorLanes& out) const noexcept;
    void filter(const Tile& tile, const AxisSamples& s, const AxisSamples& t, std::size_t count, ColorLanes& out) const noexcept;
    void average_middles(const Tile& tile, const AxisSamples& s, const AxisSamples& t, std::size_t count, ColorLanes& out) const noexcept;
    void convert(const ColorLanes& source, std::size_t count, ColorLanes& out) const noexcept;

    const TextureMemory& memory_;
    const RenderState& state_;
    TextureNeeds needs_;
    TextureSlopes slopes_;
    unsigned tile_ = 0;
    unsigned highest_level_ = 0;
};

} // namespace ravenemu::n64
