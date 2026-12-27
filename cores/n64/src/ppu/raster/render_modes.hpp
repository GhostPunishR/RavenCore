#pragma once

#include <array>
#include <cstdint>

// Ce que disent les commandes SET_OTHER_MODES et SET_COMBINE_MODE, une fois
// leurs bits rangés par fonction.
namespace ravenemu::n64 {

[[nodiscard]] constexpr std::uint32_t command_bits(std::uint64_t word, unsigned lowest, unsigned count) noexcept {
    return static_cast<std::uint32_t>((word >> lowest) & ((std::uint64_t{1} << count) - 1U));
}
[[nodiscard]] constexpr bool command_bit(std::uint64_t word, unsigned bit) noexcept { return ((word >> bit) & 1U) != 0; }

enum class CycleType : std::uint8_t { one_cycle, two_cycles, copy, fill };
enum class DitherPattern : std::uint8_t { magic_square, bayer, noise, none };
enum class AlphaDither : std::uint8_t { same, inverted, noise, none };
enum class DepthMode : std::uint8_t { opaque, interpenetrating, transparent, decal };
enum class CoverageMode : std::uint8_t { clamp, wrap, full, keep };

// Entrées du mélangeur : couleurs P et Q, facteurs A et B.
enum class BlendColor : std::uint8_t { pixel, memory, blend, fog };
enum class BlendAlpha : std::uint8_t { pixel, fog, shade, zero };
enum class BlendFactor : std::uint8_t { inverse_alpha, memory_coverage, one, zero };

struct BlendCycle {
    BlendColor p = BlendColor::pixel;
    BlendAlpha a = BlendAlpha::pixel;
    BlendColor q = BlendColor::pixel;
    BlendFactor b = BlendFactor::inverse_alpha;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(p, a, q, b);
        archive.require(p <= BlendColor::fog && a <= BlendAlpha::zero && q <= BlendColor::fog && b <= BlendFactor::zero);
    }
};

struct RenderModes {
    CycleType cycle_type = CycleType::one_cycle;
    bool perspective = false;
    bool detail = false;
    bool sharpen = false;
    bool level_of_detail = false;
    bool palette = false;
    bool intensity_palette = false; // IA16 au lieu de RGBA16
    bool filtered = false;          // trois points au lieu d'un
    bool middle_average = false;    // moyenne des quatre au milieu exact
    std::array<bool, 2> color_texture{}; // par cycle : faux, la texture passe par la conversion YUV
    bool convert_previous = false;       // le second cycle convertit le résultat du premier
    bool chroma_key = false;
    DitherPattern color_dither = DitherPattern::magic_square;
    AlphaDither alpha_dither = AlphaDither::same;
    std::array<BlendCycle, 2> blend{};
    bool force_blend = false;
    bool coverage_to_alpha = false;
    bool coverage_times_alpha = false;
    DepthMode depth_mode = DepthMode::opaque;
    CoverageMode coverage_mode = CoverageMode::clamp;
    bool color_on_coverage = false;
    bool image_read = false;
    bool depth_update = false;
    bool depth_compare = false;
    bool anti_alias = false;
    bool primitive_depth = false;
    bool dither_alpha_compare = false;
    bool alpha_compare = false;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(cycle_type, perspective, detail, sharpen, level_of_detail, palette, intensity_palette, filtered, middle_average, color_texture);
        archive(convert_previous, chroma_key, color_dither, alpha_dither, blend, force_blend, coverage_to_alpha, coverage_times_alpha);
        archive(depth_mode, coverage_mode, color_on_coverage, image_read, depth_update, depth_compare, anti_alias, primitive_depth);
        archive(dither_alpha_compare, alpha_compare);
        archive.require(cycle_type <= CycleType::fill && color_dither <= DitherPattern::none && alpha_dither <= AlphaDither::none &&
                        depth_mode <= DepthMode::decal && coverage_mode <= CoverageMode::keep);
    }

    [[nodiscard]] static constexpr RenderModes decode(std::uint64_t word) noexcept {
        RenderModes modes;
        modes.cycle_type = static_cast<CycleType>(command_bits(word, 52, 2));
        modes.perspective = command_bit(word, 51);
        modes.detail = command_bit(word, 50);
        modes.sharpen = command_bit(word, 49);
        modes.level_of_detail = command_bit(word, 48);
        modes.palette = command_bit(word, 47);
        modes.intensity_palette = command_bit(word, 46);
        modes.filtered = command_bit(word, 45);
        modes.middle_average = command_bit(word, 44);
        modes.color_texture = {command_bit(word, 43), command_bit(word, 42)};
        modes.convert_previous = command_bit(word, 41);
        modes.chroma_key = command_bit(word, 40);
        modes.color_dither = static_cast<DitherPattern>(command_bits(word, 38, 2));
        modes.alpha_dither = static_cast<AlphaDither>(command_bits(word, 36, 2));
        for (unsigned cycle = 0; cycle < 2; ++cycle) {
            const unsigned shift = 2U * (1U - cycle);
            modes.blend[cycle] = {static_cast<BlendColor>(command_bits(word, 28U + shift, 2)),
                                  static_cast<BlendAlpha>(command_bits(word, 24U + shift, 2)),
                                  static_cast<BlendColor>(command_bits(word, 20U + shift, 2)),
                                  static_cast<BlendFactor>(command_bits(word, 16U + shift, 2))};
        }
        modes.force_blend = command_bit(word, 14);
        modes.coverage_to_alpha = command_bit(word, 13);
        modes.coverage_times_alpha = command_bit(word, 12);
        modes.depth_mode = static_cast<DepthMode>(command_bits(word, 10, 2));
        modes.coverage_mode = static_cast<CoverageMode>(command_bits(word, 8, 2));
        modes.color_on_coverage = command_bit(word, 7);
        modes.image_read = command_bit(word, 6);
        modes.depth_update = command_bit(word, 5);
        modes.depth_compare = command_bit(word, 4);
        modes.anti_alias = command_bit(word, 3);
        modes.primitive_depth = command_bit(word, 2);
        modes.dither_alpha_compare = command_bit(word, 1);
        modes.alpha_compare = command_bit(word, 0);
        return modes;
    }
};

// Le combineur calcule (A - B) * C + D, une fois par cycle, à part pour la
// couleur et pour l'alpha. Les numéros sont ceux de la commande.
struct CombineCycle {
    std::uint8_t color_a = 0, color_b = 0, color_c = 0, color_d = 0;
    std::uint8_t alpha_a = 0, alpha_b = 0, alpha_c = 0, alpha_d = 0;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(color_a, color_b, color_c, color_d, alpha_a, alpha_b, alpha_c, alpha_d);
        archive.require(color_a <= 15 && color_b <= 15 && color_c <= 31 && color_d <= 7 && alpha_a <= 7 && alpha_b <= 7 && alpha_c <= 7 && alpha_d <= 7);
    }
};

[[nodiscard]] constexpr std::array<CombineCycle, 2> decode_combine(std::uint64_t word) noexcept {
    const auto field = [word](unsigned lowest, unsigned count) { return static_cast<std::uint8_t>(command_bits(word, lowest, count)); };
    return {{{field(52, 4), field(28, 4), field(47, 5), field(15, 3), field(44, 3), field(12, 3), field(41, 3), field(9, 3)},
             {field(37, 4), field(24, 4), field(32, 5), field(6, 3), field(21, 3), field(3, 3), field(18, 3), field(0, 3)}}};
}

} // namespace ravenemu::n64
