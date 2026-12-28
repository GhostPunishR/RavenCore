#pragma once

#include "ppu/raster/drawing_settings.hpp"
#include "ppu/raster/texture_cache.hpp"
#include "ppu/raster/triangle.hpp"

#include <array>
#include <cstdint>

// Peint les pixels d'un triangle : textures, éclairage, combineurs, tests et mélange.
// Il lit les réglages sans les changer, et garde pour lui sa place de travail et les
// textures déjà lues.
namespace ravenemu::n3ds {

class Painter {
public:
    explicit Painter(PhysicalMemory& memory) : cache_(memory) {}

    // Les textures lues pour un autre âge ne servent plus : la mémoire a pu changer.
    void use_textures(std::uint32_t age) noexcept {
        if (age != texture_age_) cache_.invalidate();
        texture_age_ = age;
    }
    // Peint les lignes `begin` à `end`, exclue, du triangle.
    void paint(const DrawingSettings& settings, const PreparedTriangle& triangle, std::int64_t begin, std::int64_t end);

private:
    void paint_columns(std::int64_t row, std::int64_t first, std::int64_t last);
    void paint_batch(std::int64_t row, std::int64_t first, std::uint32_t count);

    // Étapes d'un lot
    void interpolate_depth(std::int64_t row, std::int64_t first) noexcept;
    void interpolate_values(std::int64_t row, std::int64_t first) noexcept;
    void sample_textures(FragmentMask mask);
    // Pas parcourus d'un pixel au suivant dans une texture de cette taille.
    void measure_footprint(std::size_t coordinates, float width, float height, PerFragment<float>& footprint) const noexcept;
    [[nodiscard]] FragmentMask test_alpha() const noexcept;

    TextureCache cache_;
    std::uint32_t texture_age_{};
    const DrawingSettings* settings_{};
    const PreparedTriangle* triangle_{};
    FragmentBatch batch_;
    FrameBuffer::Tests tests_;
    ColorCombiner::Inputs inputs_{};
    ColorBatch output_;
};

} // namespace ravenemu::n3ds
