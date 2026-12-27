#include "ppu/raster/blender.hpp"

#include "ppu/raster/point_noise.hpp"

#include <algorithm>

namespace ravenemu::n64 {

namespace {

using DitherMatrix = std::array<std::uint8_t, 16>;

// Seuils de la trame, par ligne de quatre points. Une composante est arrondie
// vers le haut quand ses trois bits de poids faible dépassent le seuil.
//
// Le « carré magique » : chaque ligne et chaque colonne ont la même somme.
constexpr DitherMatrix magic_square{0, 6, 1, 7, 4, 2, 5, 3, 3, 5, 2, 4, 7, 1, 6, 0};
// La matrice de Bayer d'ordre quatre, ramenée de seize niveaux à huit.
constexpr DitherMatrix bayer{0, 4, 1, 5, 4, 0, 5, 1, 3, 7, 2, 6, 7, 3, 6, 2};

} // namespace

void Blender::configure() noexcept {
    const bool two_cycles = state_.modes.cycle_type == CycleType::two_cycles;
    uses_memory_ = uses_shade_alpha_ = false;
    for (unsigned cycle = 0; cycle < (two_cycles ? 2U : 1U); ++cycle) {
        const BlendCycle& inputs = state_.modes.blend[cycle];
        uses_memory_ = uses_memory_ || inputs.p == BlendColor::memory || inputs.q == BlendColor::memory;
        uses_shade_alpha_ = uses_shade_alpha_ || inputs.a == BlendAlpha::shade;
    }
    uses_noise_ = state_.modes.color_dither == DitherPattern::noise || state_.modes.alpha_dither == AlphaDither::noise ||
                  (state_.modes.alpha_compare && state_.modes.dither_alpha_compare);
}

void Blender::run(const FragmentBatch& batch, const ColorImage& image) noexcept {
    prepare_dither(batch);
    apply_coverage(batch);
    select_written(batch);
    find_blended(batch);
    blend(batch, image);
    store_coverage(batch);
    if (state_.modes.color_dither != DitherPattern::none) dither_colors(batch.count);
}

void Blender::prepare_dither(const FragmentBatch& batch) noexcept {
    const std::size_t count = batch.count;
    const DitherPattern color = state_.modes.color_dither;
    const AlphaDither alpha = state_.modes.alpha_dither;
    if (color == DitherPattern::none && alpha == AlphaDither::none) {
        std::fill_n(alpha_dither_.begin(), count, std::uint8_t{0});
        return;
    }
    // Sans trame pour la couleur, l'alpha prend celle de Bayer ; quand elle est
    // au hasard, le carré magique.
    const bool uses_bayer = color == DitherPattern::bayer || color == DitherPattern::none;
    const DitherMatrix matrix = uses_bayer ? bayer : magic_square;
    for (std::size_t i = 0; i < count; ++i) color_dither_[i] = matrix[batch.dither_cell[i]];
    switch (alpha) {
    case AlphaDither::same: std::copy_n(color_dither_.begin(), count, alpha_dither_.begin()); break;
    case AlphaDither::inverted:
        for (std::size_t i = 0; i < count; ++i) alpha_dither_[i] = color_dither_[i] ^ 7U;
        break;
    case AlphaDither::noise:
        for (std::size_t i = 0; i < count; ++i) alpha_dither_[i] = static_cast<std::uint8_t>(NoiseBits::alpha_dither(batch.noise[i]));
        break;
    case AlphaDither::none: std::fill_n(alpha_dither_.begin(), count, std::uint8_t{0}); break;
    }
    if (color == DitherPattern::noise) {
        for (std::size_t i = 0; i < count; ++i) color_dither_[i] = static_cast<std::uint8_t>(NoiseBits::color_dither(batch.noise[i]));
    }
}

// L'alpha peut réduire la couverture, et la couverture servir d'alpha.
void Blender::apply_coverage(const FragmentBatch& batch) noexcept {
    const std::size_t count = batch.count;
    const auto& combined = batch.combined[3];
    if (!state_.modes.coverage_times_alpha && !state_.modes.coverage_to_alpha) { // le cas ordinaire
        for (std::size_t i = 0; i < count; ++i) coverage_[i] = batch.coverage[i];
        for (std::size_t i = 0; i < count; ++i) {
            alpha_[i] = std::min(static_cast<std::int16_t>(combined[i] + alpha_dither_[i]), std::int16_t{0xFF});
        }
        return;
    }
    const bool times_alpha = state_.modes.coverage_times_alpha;
    const bool to_alpha = state_.modes.coverage_to_alpha;
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t alpha = combined[i];
        std::int32_t coverage = batch.coverage[i];
        std::int32_t product = coverage << 5;
        if (times_alpha) {
            product = ((alpha + (alpha == 0xFF ? 1 : 0)) * coverage + 4) >> 3;
            coverage = product >> 5;
        }
        coverage_[i] = static_cast<std::uint8_t>(coverage);
        alpha_[i] = static_cast<std::int16_t>(std::min(to_alpha ? product : alpha + alpha_dither_[i], 0xFF));
    }
}

void Blender::select_written(const FragmentBatch& batch) noexcept {
    const std::size_t count = batch.count;
    // Avec l'anticrénelage, tout point touché s'écrit ; sans lui, seulement si
    // son coin haut gauche est dans la figure.
    if (state_.modes.anti_alias) {
        for (std::size_t i = 0; i < count; ++i) written_[i] = coverage_[i] != 0 ? 1U : 0U;
    } else {
        std::copy_n(batch.corner_covered.begin(), count, written_.begin());
    }
    if (!state_.modes.alpha_compare) return;
    const bool noisy = state_.modes.dither_alpha_compare;
    const std::int32_t fixed = state_.blend_color.alpha;
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t threshold = noisy ? static_cast<std::int32_t>(NoiseBits::alpha_threshold(batch.noise[i])) : fixed;
        written_[i] = alpha_[i] < threshold ? std::uint8_t{0} : written_[i];
    }
}

// Sans mélange forcé, seuls se mélangent les bords : les points que ni la
// figure ni ce qui était déjà là ne couvrent en entier.
void Blender::find_blended(const FragmentBatch& batch) noexcept {
    const std::size_t count = batch.count;
    if (state_.modes.force_blend || !state_.modes.anti_alias) {
        std::fill_n(blended_.begin(), count, static_cast<std::uint8_t>(state_.modes.force_blend ? 1U : 0U));
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto sum = static_cast<std::uint8_t>(coverage_[i] + batch.memory_coverage[i]);
        blended_[i] = static_cast<std::uint8_t>((sum < 8 ? 1U : 0U) & batch.farther[i]);
    }
}

void Blender::blend(const FragmentBatch& batch, const ColorImage& image) noexcept {
    const RenderModes& modes = state_.modes;
    const bool two_cycles = modes.cycle_type == CycleType::two_cycles;
    if (uses_memory_) image.read_colors(batch, memory_);
    for (unsigned channel = 0; channel < 3; ++channel) {
        std::copy_n(batch.combined[channel].begin(), batch.count, colors_[channel].begin());
    }
    if (two_cycles) blend_cycle(modes.blend[0], false, batch);
    blend_cycle(modes.blend[two_cycles ? 1U : 0U], true, batch);
}

// Mélange P et Q selon A et B. Trois sortes de points, par cycle : mélangés,
// laissés tels quels, ou qui gardent la couleur Q.
void Blender::blend_cycle(const BlendCycle& cycle, bool last, const FragmentBatch& batch) noexcept {
    const std::size_t count = batch.count;
    const bool divided = last && !state_.modes.force_blend;
    Lane<std::int16_t> a;
    Lane<std::int16_t> b;
    blend_factors(cycle, divided, batch, a, b);

    Lane<std::int16_t> mixed; // masques
    if (last) {
        for (std::size_t i = 0; i < count; ++i) mixed[i] = static_cast<std::int16_t>(-static_cast<std::int16_t>(blended_[i]));
        if (cycle.a == BlendAlpha::pixel && cycle.b == BlendFactor::inverse_alpha) {
            // Un point opaque passe tel quel, sans perdre au passage le peu que
            // coûte un facteur de 31 sur 32.
            for (std::size_t i = 0; i < count; ++i) mixed[i] = alpha_[i] == 0xFF ? std::int16_t{0} : mixed[i];
        }
    } else {
        std::fill_n(mixed.begin(), count, std::int16_t{-1});
    }
    Lane<std::int16_t> keeps_memory;
    const bool may_keep_memory = last && state_.modes.color_on_coverage;
    if (may_keep_memory) {
        for (std::size_t i = 0; i < count; ++i) keeps_memory[i] = coverage_[i] + batch.memory_coverage[i] < 8 ? std::int16_t{-1} : std::int16_t{0};
    }

    // P et Q peuvent être la couleur même que l'on remplace : une composante
    // après l'autre, elles se lisent avant d'être écrites.
    for (unsigned channel = 0; channel < 3; ++channel) {
        Lane<std::int16_t> fixed_p;
        Lane<std::int16_t> fixed_q;
        const std::int16_t* p = color_lane(cycle.p, channel, count, fixed_p);
        const std::int16_t* q = color_lane(cycle.q, channel, count, fixed_q);
        std::int16_t* result = colors_[channel].data();
        if (may_keep_memory) {
            for (std::size_t i = 0; i < count; ++i) mixed_color_[i] = static_cast<std::int16_t>((p[i] & ~keeps_memory[i]) | (q[i] & keeps_memory[i]));
            for (std::size_t i = 0; i < count; ++i) mixed[i] = static_cast<std::int16_t>(mixed[i] & ~keeps_memory[i]);
            p = mixed_color_.data();
        }
        if (divided) {
            divide_colors(p, q, a, b, mixed, count, result);
        } else {
            for (std::size_t i = 0; i < count; ++i) {
                // Une somme plus claire que le blanc repasse par le noir.
                const auto sum = static_cast<std::int16_t>((static_cast<std::int16_t>(p[i] * a[i] + q[i] * (b[i] + 1)) >> 5) & 0xFF);
                result[i] = static_cast<std::int16_t>((sum & mixed[i]) | (p[i] & ~mixed[i]));
            }
        }
    }
}

// Les deux facteurs, sur cinq bits.
void Blender::blend_factors(const BlendCycle& cycle, bool divided, const FragmentBatch& batch, Lane<std::int16_t>& a,
                            Lane<std::int16_t>& b) const noexcept {
    const std::size_t count = batch.count;
    switch (cycle.a) {
    case BlendAlpha::pixel:
        for (std::size_t i = 0; i < count; ++i) a[i] = static_cast<std::int16_t>(alpha_[i] >> 3);
        break;
    case BlendAlpha::shade:
        for (std::size_t i = 0; i < count; ++i) a[i] = static_cast<std::int16_t>(batch.shade[3][i] >> 3);
        break;
    case BlendAlpha::fog: std::fill_n(a.begin(), count, static_cast<std::int16_t>(state_.fog_color.alpha >> 3)); break;
    case BlendAlpha::zero: std::fill_n(a.begin(), count, std::int16_t{0}); break;
    }
    switch (cycle.b) {
    case BlendFactor::inverse_alpha:
        for (std::size_t i = 0; i < count; ++i) b[i] = static_cast<std::int16_t>(31 - a[i]);
        break;
    case BlendFactor::memory_coverage: // les deux facteurs n'ont plus que trois bits
        for (std::size_t i = 0; i < count; ++i) a[i] = static_cast<std::int16_t>(a[i] & ~3);
        for (std::size_t i = 0; i < count; ++i) b[i] = static_cast<std::int16_t>((batch.memory_coverage[i] << 2) | 3);
        break;
    case BlendFactor::one: std::fill_n(b.begin(), count, std::int16_t{31}); break;
    case BlendFactor::zero: std::fill_n(b.begin(), count, std::int16_t{0}); break;
    }
    if (!divided) return;
    for (std::size_t i = 0; i < count; ++i) a[i] = static_cast<std::int16_t>(a[i] & ~3);
    for (std::size_t i = 0; i < count; ++i) b[i] = static_cast<std::int16_t>(b[i] & ~3);
}

// Une entrée de couleur ; une couleur fixe est étalée dans `fixed`.
const std::int16_t* Blender::color_lane(BlendColor source, unsigned channel, std::size_t count, Lane<std::int16_t>& fixed) const noexcept {
    if (source == BlendColor::pixel) return colors_[channel].data();
    if (source == BlendColor::memory) return memory_[channel].data();
    const RenderColor& color = source == BlendColor::blend ? state_.blend_color : state_.fog_color;
    std::fill_n(fixed.begin(), count, static_cast<std::int16_t>(channel == 0 ? color.red : channel == 1 ? color.green : color.blue));
    return fixed.data();
}

// La somme divisée par celle des facteurs. Réduits à trois bits, ils laissent
// un diviseur de un à quinze : multiplier par son inverse donne le quotient
// exact, le dividende restant sous 65536 / 15.
void Blender::divide_colors(const std::int16_t* p, const std::int16_t* q, const Lane<std::int16_t>& a, const Lane<std::int16_t>& b,
                            const Lane<std::int16_t>& mixed, std::size_t count, std::int16_t* result) noexcept {
    static constexpr auto inverses = [] {
        std::array<std::int32_t, 16> table{};
        for (std::int32_t divisor = 1; divisor < 16; ++divisor) table[static_cast<std::size_t>(divisor)] = (0x10000 + divisor - 1) / divisor;
        return table;
    }();
    for (std::size_t i = 0; i < count; ++i) {
        if (mixed[i] == 0) {
            result[i] = p[i];
            continue;
        }
        const std::int32_t weight_p = a[i] >> 2;
        const std::int32_t weight_q = (b[i] >> 2) + 1;
        const std::int32_t sum = p[i] * weight_p + q[i] * weight_q;
        result[i] = static_cast<std::int16_t>((sum * inverses[static_cast<std::size_t>(weight_p + weight_q)]) >> 16);
    }
}

void Blender::store_coverage(const FragmentBatch& batch) noexcept {
    const std::size_t count = batch.count;
    const auto& memory = batch.memory_coverage;
    switch (state_.modes.coverage_mode) {
    case CoverageMode::clamp:
        for (std::size_t i = 0; i < count; ++i) {
            const auto sum = static_cast<std::uint8_t>(coverage_[i] + memory[i]);
            const auto bounded = std::min(sum, std::uint8_t{7});
            const auto alone = static_cast<std::uint8_t>((coverage_[i] + 7U) & 7U);
            stored_coverage_[i] = blended_[i] != 0 ? bounded : alone;
        }
        break;
    case CoverageMode::wrap:
        for (std::size_t i = 0; i < count; ++i) stored_coverage_[i] = static_cast<std::uint8_t>((coverage_[i] + memory[i]) & 7U);
        break;
    case CoverageMode::full: std::fill_n(stored_coverage_.begin(), count, std::uint8_t{7}); break;
    case CoverageMode::keep: std::copy_n(memory.begin(), count, stored_coverage_.begin()); break;
    }
}

void Blender::dither_colors(std::size_t count) noexcept {
    for (unsigned channel = 0; channel < 3; ++channel) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::int32_t color = colors_[channel][i];
            const std::int32_t rounded = std::min((color & 0xF8) + 8, 0xFF);
            colors_[channel][i] = static_cast<std::int16_t>((color & 7) > color_dither_[i] ? rounded : color);
        }
    }
}

} // namespace ravenemu::n64
