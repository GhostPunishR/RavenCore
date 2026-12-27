#include "ppu/raster/rasterizer.hpp"

#include "ppu/raster/depth_format.hpp"
#include "ppu/raster/nine_bit_color.hpp"

#include <algorithm>
#include <bit>
#include <numeric>

namespace ravenemu::n64 {

namespace {

// Les valeurs interpolées débordent comme sur la console : sur 32 bits.
[[nodiscard]] constexpr std::int32_t wrapping_step(std::int32_t from, std::int32_t slope, std::int32_t steps) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(from) + static_cast<std::uint32_t>(slope) * static_cast<std::uint32_t>(steps));
}

// Une grandeur au coin haut gauche du point `x` de cette ligne.
[[nodiscard]] constexpr std::int32_t value_at(const Primitive& primitive, const Gradient& gradient, const EdgeRow& row, std::int32_t x) noexcept {
    const std::int64_t distance = std::int64_t{x} * 0x10000 - row.major_x;
    const std::int64_t value = primitive.on_major_edge(gradient, row.row) + ((gradient.across * distance) >> 16);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(value));
}

// Le décalage vers le premier petit carré couvert, en quarts de point.
[[nodiscard]] constexpr std::int32_t shifted_to_sample(const Gradient& gradient, std::int32_t value, unsigned sample) noexcept {
    const auto down = static_cast<std::int32_t>(sample / 2U);
    const auto across = static_cast<std::int32_t>((sample & 1U) * 2U + (static_cast<unsigned>(down) & 1U));
    return wrapping_step(wrapping_step(value, gradient.across >> 2, across), gradient.down >> 2, down);
}

// Une profondeur interpolée, ramenée à 18 bits et bornée : juste au-dessus du
// maximum elle y reste, au-delà elle compte comme négative.
[[nodiscard]] constexpr std::int32_t bounded_depth(std::int32_t value) noexcept {
    const std::int32_t depth = value >> 13;
    return depth >= 0 ? depth : depth < -0x20000 ? farthest_depth : 0;
}

[[nodiscard]] std::uint32_t row_points(const EdgeRow& row) noexcept { return static_cast<std::uint32_t>(row.last - row.first + 1); }

} // namespace

void Rasterizer::draw(const Primitive& primitive, Rows rows) noexcept {
    noise_.next_primitive();
    if (rows == Rows::none) return;
    rows_ = rows;
    if (!configured_) configure();
    switch (state_.modes.cycle_type) {
    case CycleType::fill: fill(primitive); break;
    case CycleType::copy: copy(primitive); break;
    default: shade(primitive); break;
    }
}

void Rasterizer::configure() noexcept {
    configured_ = true;
    combiner_.configure(state_);
    blender_.configure();
    const TextureNeeds needs = combiner_.texture_needs();
    shaded_ = combiner_.uses_shade() || blender_.uses_shade_alpha();
    textured_ = needs.any();
    deep_ = state_.modes.depth_compare || state_.modes.depth_update;
    noisy_ = combiner_.uses_noise() || blender_.uses_noise();
}

// Remplissage : la couleur de 32 bits se répète le long de la mémoire.
void Rasterizer::fill(const Primitive& primitive) noexcept {
    EdgeWalker walker(primitive, state_.scissor, true, rows_);
    EdgeRow row;
    while (walker.next(row)) {
        const std::uint32_t line = static_cast<std::uint32_t>(row.y) * state_.color_image.width;
        image_.fill_row(line + static_cast<std::uint32_t>(row.first), row_points(row), state_.fill_color);
    }
}

void Rasterizer::copy(const Primitive& primitive) noexcept {
    EdgeWalker walker(primitive, state_.scissor, true, rows_);
    EdgeRow row;
    while (walker.next(row)) {
        copy_row(primitive, row);
    }
}

void Rasterizer::shade(const Primitive& primitive) noexcept {
    texture_unit_.begin(combiner_.texture_needs(), primitive.tile, primitive.highest_level,
                        {{primitive.texture[0].across, primitive.texture[1].across, primitive.texture[2].across},
                         {primitive.texture[0].down, primitive.texture[1].down, primitive.texture[2].down}});
    depth_.begin(primitive.depth.across, primitive.depth.down);
    EdgeWalker walker(primitive, state_.scissor, false, rows_);
    EdgeRow row;
    while (walker.next(row)) {
        trim(row);
        emit(primitive, row);
    }
    flush();
}

void Rasterizer::trim(EdgeRow& row) const noexcept {
    const unsigned needed = state_.modes.anti_alias ? 0xFFU : 1U;
    while (row.first <= row.last && row.first < row.full_first && (covered_samples(row, row.first) & needed) == 0) ++row.first;
    while (row.first <= row.last && row.last > row.full_last && (covered_samples(row, row.last) & needed) == 0) --row.last;
}

void Rasterizer::emit(const Primitive& primitive, const EdgeRow& row) noexcept {
    std::int32_t x = row.first;
    while (x <= row.last) {
        const std::size_t count = std::min(batch_capacity - batch_.count, static_cast<std::size_t>(row.last - x + 1));
        emit_part(primitive, row, x, count);
        x += static_cast<std::int32_t>(count);
        if (batch_.count == batch_capacity) flush();
    }
}

void Rasterizer::emit_part(const Primitive& primitive, const EdgeRow& row, std::int32_t x, std::size_t count) noexcept {
    const std::size_t base = batch_.count;
    const auto at = static_cast<std::ptrdiff_t>(base);
    const auto length = static_cast<std::ptrdiff_t>(count);
    const std::uint32_t pixel = static_cast<std::uint32_t>(row.y) * state_.color_image.width + static_cast<std::uint32_t>(x);
    const std::uint32_t cell_row = (static_cast<std::uint32_t>(row.y) & 3U) << 2U;
    // Chaque grandeur a sa boucle, que le compilateur traite par blocs.
    std::iota(batch_.pixel.begin() + at, batch_.pixel.begin() + at + length, pixel);
    for (std::size_t i = 0; i < count; ++i) {
        batch_.dither_cell[base + i] = static_cast<std::uint8_t>(cell_row | ((static_cast<std::uint32_t>(x) + static_cast<std::uint32_t>(i)) & 3U));
    }
    std::fill_n(batch_.coverage.begin() + at, length, std::uint8_t{8});
    std::fill_n(batch_.corner_covered.begin() + at, length, std::uint8_t{1});
    const auto interpolate = [&](const Gradient& gradient, auto& lane, auto convert) {
        const std::int32_t start = value_at(primitive, gradient, row, x);
        const std::int32_t across = gradient.across;
        auto* out = lane.data() + base;
        for (std::size_t i = 0; i < count; ++i) out[i] = convert(wrapping_step(start, across, static_cast<std::int32_t>(i)));
    };
    const auto unchanged = [](std::int32_t value) { return value; };
    if (shaded_) {
        for (unsigned channel = 0; channel < 4; ++channel) {
            interpolate(primitive.shade[channel], batch_.shade[channel], [](std::int32_t value) { return to_byte_color(value >> 16); });
        }
    }
    if (textured_) {
        interpolate(primitive.texture[0], batch_.s, unchanged);
        interpolate(primitive.texture[1], batch_.t, unchanged);
        interpolate(primitive.texture[2], batch_.w, unchanged);
    }
    if (deep_) interpolate(primitive.depth, batch_.depth, bounded_depth);

    const std::int32_t end = x + static_cast<std::int32_t>(count);
    for (std::int32_t edge = x; edge < std::min(end, row.full_first); ++edge) {
        emit_edge(primitive, row, edge, base + static_cast<std::size_t>(edge - x));
    }
    for (std::int32_t edge = std::max({x, row.full_first, row.full_last + 1}); edge < end; ++edge) {
        emit_edge(primitive, row, edge, base + static_cast<std::size_t>(edge - x));
    }
    if (deep_ && state_.modes.primitive_depth) {
        const std::int32_t depth = (state_.primitive_depth & 0x7FFF) << 3;
        std::fill_n(batch_.depth.begin() + at, length, depth);
    }
    batch_.count += count;
}

// Un point couvert en partie : sa couleur et sa profondeur sont prises là où
// la figure le touche, pour ne pas déborder de ses bords.
void Rasterizer::emit_edge(const Primitive& primitive, const EdgeRow& row, std::int32_t x, std::size_t at) noexcept {
    const std::uint32_t samples = covered_samples(row, x);
    batch_.coverage[at] = static_cast<std::uint8_t>(std::popcount(samples));
    batch_.corner_covered[at] = static_cast<std::uint8_t>(samples & 1U);
    if (samples == 0 || (samples & 1U) != 0) return;
    const auto sample = static_cast<unsigned>(std::countr_zero(samples));
    if (shaded_) {
        for (unsigned channel = 0; channel < 4; ++channel) {
            const Gradient& gradient = primitive.shade[channel];
            batch_.shade[channel][at] = to_byte_color(shifted_to_sample(gradient, value_at(primitive, gradient, row, x), sample) >> 16);
        }
    }
    if (deep_) batch_.depth[at] = bounded_depth(shifted_to_sample(primitive.depth, value_at(primitive, primitive.depth, row, x), sample));
}

void Rasterizer::flush() noexcept {
    const RenderModes& modes = state_.modes;
    if (batch_.count != 0) {
        if (modes.image_read) {
            image_.read_coverage(batch_);
        } else {
            batch_.memory_coverage.fill(7);
        }
        if (modes.depth_compare) {
            depth_.test(batch_);
        } else {
            batch_.farther.fill(1);
        }
    }
    if (batch_.count != 0) {
        if (noisy_) {
            for (std::size_t i = 0; i < batch_.count; ++i) batch_.noise[i] = noise_.at(batch_.pixel[i]);
        }
        texture_unit_.run(batch_);
        combiner_.run(batch_);
        blender_.run(batch_, image_);
        image_.write(batch_, blender_.colors(), blender_.coverage(), blender_.written());
        if (modes.depth_update) depth_.write(batch_, blender_.written());
    }
    batch_.count = 0;
}

} // namespace ravenemu::n64
