#pragma once

#include "memory/rdram.hpp"
#include "ppu/raster/command_processor.hpp"
#include "ppu/raster/drawing_forecast.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

// De quoi écrire des listes de commandes du RDP, et une petite image où les
// exécuter.
namespace ravenemu::n64::testing {

namespace rdp {

using Word = std::uint64_t;
using List = std::vector<Word>;

constexpr Word command(unsigned code, Word fields = 0) { return (Word{code} << 56U) | fields; }

constexpr Word full_sync = command(0x29);

constexpr Word image(unsigned code, TexelFormat format, TexelSize size, std::uint32_t width, std::uint32_t address) {
    return command(code, (static_cast<Word>(format) << 53U) | (static_cast<Word>(size) << 51U) | (Word{width - 1U} << 32U) | address);
}
constexpr Word color_image(TexelFormat format, TexelSize size, std::uint32_t width, std::uint32_t address) { return image(0x3F, format, size, width, address); }
constexpr Word texture_image(TexelFormat format, TexelSize size, std::uint32_t width, std::uint32_t address) { return image(0x3D, format, size, width, address); }
constexpr Word depth_image(std::uint32_t address) { return command(0x3E, address); }

// Les zones se donnent en quarts de point.
constexpr Word area(unsigned code, unsigned left, unsigned top, unsigned right, unsigned bottom, unsigned tile = 0) {
    return command(code, (Word{left} << 44U) | (Word{top} << 32U) | (Word{tile} << 24U) | (Word{right} << 12U) | bottom);
}
constexpr Word scissor(unsigned left, unsigned top, unsigned right, unsigned bottom) { return area(0x2D, left, top, right, bottom); }
constexpr Word tile_size(unsigned left, unsigned top, unsigned right, unsigned bottom, unsigned tile = 0) { return area(0x32, left, top, right, bottom, tile); }
constexpr Word load_tile(unsigned left, unsigned top, unsigned right, unsigned bottom, unsigned tile = 0) { return area(0x34, left, top, right, bottom, tile); }
constexpr Word load_palette(unsigned first, unsigned last, unsigned tile) { return area(0x30, first * 4U, 0, last * 4U, 0, tile); }
constexpr Word load_block(unsigned texels, unsigned line_step, unsigned tile = 0) { return area(0x33, 0, 0, texels - 1U, line_step, tile); }
constexpr Word rectangle(unsigned left, unsigned top, unsigned right, unsigned bottom, unsigned code = 0x36, unsigned tile = 0) {
    return area(code, right, bottom, left, top, tile);
}

constexpr Word fill_color(std::uint32_t color) { return command(0x37, color); }
constexpr Word fog_color(std::uint32_t color) { return command(0x38, color); }
constexpr Word blend_color(std::uint32_t color) { return command(0x39, color); }
constexpr Word primitive_color(std::uint32_t color, unsigned level = 0) { return command(0x3A, (Word{level} << 32U) | color); }
constexpr Word environment_color(std::uint32_t color) { return command(0x3B, color); }
constexpr Word primitive_depth(unsigned depth, unsigned step) { return command(0x2E, (Word{depth} << 16U) | step); }

struct TileAxisSetup {
    unsigned mask = 0, shift = 0;
    bool clamp = false, mirror = false;
};
constexpr Word tile(TexelFormat format, TexelSize size, unsigned words_per_line, unsigned address, unsigned index = 0, unsigned palette = 0,
                    TileAxisSetup s = {}, TileAxisSetup t = {}) {
    const auto axis = [](TileAxisSetup it) { return (Word{it.clamp} << 9U) | (Word{it.mirror} << 8U) | (Word{it.mask} << 4U) | it.shift; };
    return command(0x35, (static_cast<Word>(format) << 53U) | (static_cast<Word>(size) << 51U) | (Word{words_per_line} << 41U) |
                             (Word{address / 8U} << 32U) | (Word{index} << 24U) | (Word{palette} << 20U) | (axis(t) << 10U) | axis(s));
}

// Réglages de SET_OTHER_MODES, à réunir.
constexpr Word two_cycles = Word{1} << 52U;
constexpr Word copy_mode = Word{2} << 52U;
constexpr Word fill_mode = Word{3} << 52U;
constexpr Word perspective = Word{1} << 51U;
constexpr Word level_of_detail = Word{1} << 48U;
constexpr Word palette = Word{1} << 47U;
constexpr Word intensity_palette = Word{3} << 46U;
constexpr Word filtered = Word{1} << 45U;
constexpr Word middle_average = Word{1} << 44U;
constexpr Word color_texture = Word{3} << 42U; // pas de conversion YUV
constexpr Word no_dither = Word{15} << 36U;
constexpr Word bayer_dither = (Word{1} << 38U) | (Word{3} << 36U);
constexpr Word magic_dither = Word{3} << 36U;
constexpr Word force_blend = Word{1} << 14U;
constexpr Word coverage_to_alpha = Word{1} << 13U;
constexpr Word coverage_times_alpha = Word{1} << 12U;
constexpr Word depth_mode(DepthMode mode) { return static_cast<Word>(mode) << 10U; }
constexpr Word coverage_mode(CoverageMode mode) { return static_cast<Word>(mode) << 8U; }
constexpr Word color_on_coverage = Word{1} << 7U;
constexpr Word image_read = Word{1} << 6U;
constexpr Word depth_update = Word{1} << 5U;
constexpr Word depth_compare = Word{1} << 4U;
constexpr Word anti_alias = Word{1} << 3U;
constexpr Word use_primitive_depth = Word{1} << 2U;
constexpr Word alpha_compare = Word{1};
constexpr Word blend(unsigned cycle, BlendColor p, BlendAlpha a, BlendColor q, BlendFactor b) {
    const unsigned shift = 2U * (1U - cycle);
    return (static_cast<Word>(p) << (28U + shift)) | (static_cast<Word>(a) << (24U + shift)) | (static_cast<Word>(q) << (20U + shift)) |
           (static_cast<Word>(b) << (16U + shift));
}
constexpr Word modes(Word bits) { return command(0x2F, bits); }

// (A - B) * C + D, par les numéros de la commande. Par défaut, zéro.
struct Mix {
    unsigned a = 15, b = 15, c = 31, d = 7;
};
struct AlphaMix {
    unsigned a = 7, b = 7, c = 7, d = 7;
};
constexpr unsigned combined = 0, texel0 = 1, texel1 = 2, primitive = 3, shade = 4, environment = 5, one = 6;
constexpr unsigned texel0_alpha = 8, texel1_alpha = 9; // comme facteur C
constexpr Word combine(Mix first, AlphaMix first_alpha, Mix second, AlphaMix second_alpha) {
    return command(0x3C, (Word{first.a} << 52U) | (Word{first.c} << 47U) | (Word{first_alpha.a} << 44U) | (Word{first_alpha.c} << 41U) |
                             (Word{second.a} << 37U) | (Word{second.c} << 32U) | (Word{first.b} << 28U) | (Word{second.b} << 24U) |
                             (Word{second_alpha.a} << 21U) | (Word{second_alpha.c} << 18U) | (Word{first.d} << 15U) | (Word{first_alpha.b} << 12U) |
                             (Word{first_alpha.d} << 9U) | (Word{second.d} << 6U) | (Word{second_alpha.b} << 3U) | second_alpha.d);
}
constexpr Word combine(Mix color, AlphaMix alpha = {.d = one}) { return combine(color, alpha, color, alpha); }
// Une entrée telle quelle, pour la couleur et pour l'alpha.
constexpr Word show(unsigned input) { return combine({.d = input}, {.d = input}); }

constexpr std::int32_t fixed(double value) { return static_cast<std::int32_t>(value * 65536.0); }

// Un rectangle texturé : départ en texels, avances par point et par ligne.
inline List textured_rectangle(unsigned left, unsigned top, unsigned right, unsigned bottom, double s, double t, double s_step, double t_step,
                               unsigned index = 0, bool flipped = false) {
    const auto field = [](double value, double scale) { return Word{static_cast<std::uint16_t>(static_cast<std::int32_t>(value * scale))}; };
    return {rectangle(left, top, right, bottom, flipped ? 0x25 : 0x24, index),
            (field(s, 32) << 48U) | (field(t, 32) << 32U) | (field(s_step, 1024) << 16U) | field(t_step, 1024)};
}

// Un triangle. Les ordonnées sont en quarts de ligne ; ce qui est interpolé ne
// part dans la commande que si on le demande.
inline List triangle(const Primitive& it) {
    const unsigned code = 0x08U | (it.shaded ? 4U : 0U) | (it.textured ? 2U : 0U) | (it.has_depth ? 1U : 0U);
    const auto pair = [](std::int32_t high, std::int32_t low) { return (Word{static_cast<std::uint32_t>(high)} << 32U) | static_cast<std::uint32_t>(low); };
    const auto line = [](std::int32_t y) { return Word{static_cast<std::uint32_t>(y) & 0x3FFFU}; };
    List words{command(code, (Word{it.major_on_left} << 55U) | (Word{it.highest_level} << 51U) | (Word{it.tile} << 48U) | (line(it.bottom) << 32U) |
                                 (line(it.middle) << 16U) | line(it.top)),
               pair(it.lower.x, it.lower.slope), pair(it.major.x, it.major.slope), pair(it.upper.x, it.upper.slope)};
    const auto add = [&words](std::span<const Gradient> gradients) {
        const auto join = [&gradients](auto member, unsigned shift) {
            Word word = 0;
            for (std::size_t i = 0; i < 4; ++i) {
                const std::uint32_t value = i < gradients.size() ? static_cast<std::uint32_t>(gradients[i].*member) : 0U;
                word = (word << 16U) | ((value >> shift) & 0xFFFFU);
            }
            return word;
        };
        for (const unsigned shift : {16U, 0U}) words.insert(words.end(), {join(&Gradient::start, shift), join(&Gradient::across, shift)});
        for (const unsigned shift : {16U, 0U}) words.insert(words.end(), {join(&Gradient::along, shift), join(&Gradient::down, shift)});
    };
    if (it.shaded) add(it.shade);
    if (it.textured) add(it.texture);
    if (it.has_depth) words.insert(words.end(), {pair(it.depth.start, it.depth.across), pair(it.depth.along, it.depth.down)});
    return words;
}

} // namespace rdp

// Une image de 32 points sur 16, vide, et le RDP prêt à y tracer.
struct Canvas {
    static constexpr std::uint32_t width = 32;
    static constexpr std::uint32_t height = 16;
    static constexpr std::uint32_t image = 0x100000;
    static constexpr std::uint32_t depth = 0x110000;
    static constexpr std::uint32_t texture = 0x120000;

    Rdram ram{Rdram::standard_size};
    CommandProcessor processor{ram.cells()};
    DrawingForecast forecast;

    explicit Canvas(TexelSize size = TexelSize::bits32, TexelFormat format = TexelFormat::rgba) {
        run({rdp::color_image(format, size, width, image), rdp::depth_image(depth), rdp::scissor(0, 0, width * 4, height * 4)});
        for (std::uint32_t at = 0; at < width * height; ++at) set_depth(at, 0xFFFC);
    }

    std::uint32_t run(std::span<const rdp::Word> words) {
        std::uint32_t time = 0;
        for (std::size_t at = 0; at < words.size();) {
            const std::size_t length = command_length(words[at]);
            const auto command = words.subspan(at, length);
            time += forecast.follow(command);
            processor.execute(command);
            at += length;
        }
        return time;
    }
    std::uint32_t run(std::initializer_list<rdp::Word> words) { return run(std::span<const rdp::Word>{words.begin(), words.size()}); }

    void set_depth(std::uint32_t point, std::uint16_t value) { ram.write<std::uint16_t>(depth + point * 2U, value); }
    void put(std::uint32_t offset, std::initializer_list<std::uint8_t> bytes) {
        for (const auto byte : bytes) ram.write<std::uint8_t>(texture + offset++, byte);
    }

    [[nodiscard]] std::uint8_t byte(std::uint32_t x, std::uint32_t y) const { return ram.read<std::uint8_t>(image + y * width + x); }
    [[nodiscard]] std::uint16_t half(std::uint32_t x, std::uint32_t y) const { return ram.read<std::uint16_t>(image + (y * width + x) * 2U); }
    [[nodiscard]] unsigned hidden(std::uint32_t x, std::uint32_t y) const { return ram.hidden(image + (y * width + x) * 2U); }
    // À 32 bits par point : la couleur, puis la couverture gardée.
    [[nodiscard]] std::uint32_t color(std::uint32_t x, std::uint32_t y) const { return ram.read<std::uint32_t>(image + (y * width + x) * 4U) >> 8U; }
    [[nodiscard]] unsigned coverage(std::uint32_t x, std::uint32_t y) const { return ram.read<std::uint8_t>(image + (y * width + x) * 4U + 3U) >> 5U; }
    [[nodiscard]] std::uint16_t depth_at(std::uint32_t x, std::uint32_t y) const { return ram.read<std::uint16_t>(depth + (y * width + x) * 2U); }
    [[nodiscard]] unsigned hidden_depth(std::uint32_t x, std::uint32_t y) const { return ram.hidden(depth + (y * width + x) * 2U); }
};

} // namespace ravenemu::n64::testing
