#pragma once

#include "ppu/raster/drawing_settings.hpp"
#include "ppu/raster/texture_cache.hpp"
#include "ppu/raster/triangle.hpp"
#include "ppu/work_budget.hpp"

#include <array>
#include <cstdint>

// Peint les pixels d'un triangle : textures, éclairage, combineurs, tests et mélange.
// Il lit les réglages sans les changer, et garde pour lui sa place de travail et les
// textures déjà lues.
namespace ravenemu::n3ds {

class Painter {
public:
    Painter(PhysicalMemory& memory, WorkBudget& budget) : budget_(budget), cache_(memory) {}

    // Le contenu de la mémoire a pu changer.
    void forget_textures() noexcept { cache_.invalidate(); }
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

    WorkBudget& budget_;
    TextureCache cache_;
    const DrawingSettings* settings_{};
    const PreparedTriangle* triangle_{};
    FragmentBatch batch_;
    FrameBuffer::Tests tests_;
    ColorCombiner::Inputs inputs_{};
    ColorBatch output_;
};

} // namespace ravenemu::n3ds
