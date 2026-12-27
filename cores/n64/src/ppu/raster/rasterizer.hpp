#pragma once

#include "ppu/raster/blender.hpp"
#include "ppu/raster/color_combiner.hpp"
#include "ppu/raster/color_image.hpp"
#include "ppu/raster/depth_unit.hpp"
#include "ppu/raster/edge_walker.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/point_noise.hpp"
#include "ppu/raster/primitive.hpp"
#include "ppu/raster/render_state.hpp"
#include "ppu/raster/texture_unit.hpp"

#include <cstdint>

// Remplit les figures, point par point, dans l'un des quatre modes du RDP.
namespace ravenemu::n64 {

class Rasterizer {
public:
    Rasterizer(RdramCells& ram, const TextureMemory& textures, const RenderState& state) noexcept
        : textures_(textures), state_(state), image_(ram, state.color_image), texture_unit_(textures, state), depth_(ram, state), blender_(state) {}

    // Un réglage a changé : à refaire avant le prochain tracé.
    void state_changed() noexcept { configured_ = false; }

    void draw(const Primitive& primitive, Rows rows) noexcept;

    // Le bruit et la dernière couleur d'un autre, les réglages étant les mêmes.
    void copy_state(const Rasterizer& other) noexcept {
        combiner_ = other.combiner_;
        noise_ = other.noise_;
        state_changed();
    }

    // Entre deux figures, il ne reste que le bruit et la dernière couleur.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(combiner_, noise_);
        if constexpr (Archive::loading) state_changed();
    }

private:
    void configure() noexcept;
    void fill(const Primitive& primitive) noexcept;
    void copy(const Primitive& primitive) noexcept;
    void copy_row(const Primitive& primitive, const EdgeRow& row) noexcept;
    void shade(const Primitive& primitive) noexcept;

    // Coupe les bouts d'une ligne qui ne seraient jamais écrits.
    void trim(EdgeRow& row) const noexcept;
    void emit(const Primitive& primitive, const EdgeRow& row) noexcept;
    void emit_part(const Primitive& primitive, const EdgeRow& row, std::int32_t x, std::size_t count) noexcept;
    void emit_edge(const Primitive& primitive, const EdgeRow& row, std::int32_t x, std::size_t at) noexcept;
    void flush() noexcept;

    const TextureMemory& textures_;
    const RenderState& state_;
    ColorImage image_;
    TextureUnit texture_unit_;
    DepthUnit depth_;
    ColorCombiner combiner_;
    Blender blender_;
    PointNoise noise_;
    FragmentBatch batch_;
    Rows rows_ = Rows::all; // de la figure en cours
    bool configured_ = false;
    bool shaded_ = false;   // la couleur interpolée sert à quelque chose
    bool textured_ = false; // la texture aussi
    bool deep_ = false;     // la profondeur interpolée aussi
    bool noisy_ = false;    // et le bruit
};

} // namespace ravenemu::n64
