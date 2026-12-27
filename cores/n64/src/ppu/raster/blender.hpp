#pragma once

#include "ppu/raster/color_image.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/render_state.hpp"

#include <array>
#include <cstdint>

// Le mélangeur, dernière étape d'un point : couverture finale, comparaison
// d'alpha, mélange avec l'image déjà tracée, et tramage.
namespace ravenemu::n64 {

class Blender {
public:
    explicit Blender(const RenderState& state) noexcept : state_(state) {}

    // Après tout changement d'état.
    void configure() noexcept;
    [[nodiscard]] bool uses_shade_alpha() const noexcept { return uses_shade_alpha_; }

    // Calcule les couleurs à écrire, la couverture à garder, et les points qui
    // s'écrivent vraiment.
    void run(const FragmentBatch& batch, const ColorImage& image) noexcept;

    [[nodiscard]] const ColorLanes& colors() const noexcept { return colors_; }
    [[nodiscard]] const Lane<std::uint8_t>& coverage() const noexcept { return stored_coverage_; }
    [[nodiscard]] const Lane<std::uint8_t>& written() const noexcept { return written_; }

    // Le reste se recalcule d'après les réglages.
    template <class Archive>
    void serialize(Archive& archive) { archive(noise_state_); }

private:
    void prepare_dither(const FragmentBatch& batch) noexcept;
    void fill_with_noise(Lane<std::uint8_t>& thresholds, std::size_t count) noexcept;
    void apply_coverage(const FragmentBatch& batch) noexcept;
    void select_written(const FragmentBatch& batch) noexcept;
    void blend(const FragmentBatch& batch, const ColorImage& image) noexcept;
    void blend_cycle(const BlendCycle& cycle, bool last, const FragmentBatch& batch) noexcept;
    void blend_factors(const BlendCycle& cycle, bool divided, const FragmentBatch& batch, Lane<std::int16_t>& a, Lane<std::int16_t>& b) const noexcept;
    [[nodiscard]] const std::int16_t* color_lane(BlendColor source, unsigned channel, std::size_t count, Lane<std::int16_t>& fixed) const noexcept;
    static void divide_colors(const std::int16_t* p, const std::int16_t* q, const Lane<std::int16_t>& a, const Lane<std::int16_t>& b,
                              const Lane<std::int16_t>& mixed, std::size_t count, std::int16_t* result) noexcept;
    void find_blended(const FragmentBatch& batch) noexcept;
    void store_coverage(const FragmentBatch& batch) noexcept;
    void dither_colors(std::size_t count) noexcept;
    [[nodiscard]] std::uint32_t next_noise() noexcept;

    const RenderState& state_;
    ColorLanes colors_{};
    ColorLanes memory_{};
    Lane<std::int16_t> mixed_color_{};
    Lane<std::int16_t> alpha_{};
    Lane<std::uint8_t> coverage_{};        // zéro à huit, après l'alpha
    Lane<std::uint8_t> stored_coverage_{}; // zéro à sept
    Lane<std::uint8_t> written_{};
    Lane<std::uint8_t> blended_{};
    Lane<std::uint8_t> color_dither_{};
    Lane<std::uint8_t> alpha_dither_{};
    std::uint32_t noise_state_ = 0x9E3779B9U;
    bool uses_memory_ = false;
    bool uses_shade_alpha_ = false;
};

} // namespace ravenemu::n64
