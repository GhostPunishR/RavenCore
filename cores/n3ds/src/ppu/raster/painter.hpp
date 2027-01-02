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
    // Colonnes qu'un triangle couvre sur chaque ligne d'une rangée de blocs, fins exclues.
    struct Columns {
        std::array<std::int32_t, block_side> first{}, last{};
    };
    void paint_blocks(std::uint32_t row, const Columns& columns);
    void paint_batch();

    // Étapes d'un lot
    void locate(std::int32_t x, std::uint32_t row, const Columns& columns) noexcept;
    template <class Real>
    void interpolate(const Plane<Real>& plane, PerFragment<Real>& output) const noexcept;
    void interpolate_depth() noexcept;
    void interpolate_values() noexcept;
    void sample_textures(FragmentMask mask);
    // Pas parcourus d'un pixel au suivant dans une texture de cette taille.
    void measure_footprint(std::size_t coordinates, float width, float height, PerFragment<float>& footprint) const noexcept;
    [[nodiscard]] FragmentMask test_alpha() const noexcept;

    TextureCache cache_;
    std::uint32_t texture_age_{};
    const DrawingSettings* settings_{};
    const PreparedTriangle* triangle_{};
    FragmentBatch batch_;
    // Point de départ du calcul de chaque ligne du bloc, compté en pixels depuis le premier
    // sommet, et nombre de pixels qui en séparent chaque pixel.
    std::array<float, block_side> start_x_{}, start_y_{};
    PerFragment<float> steps_{};
    FrameBuffer::Tests tests_;
    ColorCombiner::Inputs inputs_{};
    ColorBatch output_;
};

} // namespace ravenemu::n3ds
