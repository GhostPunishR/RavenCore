#include "ppu/raster/painter.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <span>

namespace ravenemu::n3ds {

namespace {

[[nodiscard]] std::uint8_t color_byte(float value) noexcept {
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(std::min(std::max(0.0F, value), 1.0F) * 255.0F + 0.5F));
}

// Colonne et ligne de chaque pixel dans son bloc.
constexpr auto lane_columns = [] {
    PerFragment<std::int32_t> columns{};
    for (std::int32_t lane = 0; lane < std::ssize(columns); ++lane) columns[static_cast<std::size_t>(lane)] = (lane & 1) | (lane >> 1 & 2);
    return columns;
}();
constexpr auto lane_rows = [] {
    PerFragment<std::uint8_t> rows{};
    for (std::uint32_t lane = 0; lane < rows.size(); ++lane) rows[lane] = static_cast<std::uint8_t>((lane >> 1U & 1U) | (lane >> 2U & 2U));
    return rows;
}();

// Pixels d'un bloc sur la ligne `row`, de la colonne `first` à la colonne `last`, exclue.
[[nodiscard]] FragmentMask row_mask(std::uint32_t row, std::int32_t first, std::int32_t last) noexcept {
    const auto from = std::max(first, 0), to = std::min(last, block_side);
    if (from >= to) return 0;
    const auto columns = (1U << to) - (1U << from);
    return ((columns & 3U) | (columns & 12U) << 2U) << (2U * (row & 1U) + 4U * (row & 2U));
}

} // namespace

void Painter::paint(const DrawingSettings& settings, const PreparedTriangle& triangle, std::int64_t begin, std::int64_t end) {
    settings_ = &settings;
    triangle_ = &triangle;
    if (!settings.lights) {
        inputs_[ColorCombiner::light_primary].fill({});
        inputs_[ColorCombiner::light_secondary].fill({});
    }
    const auto& visible = settings.visible;
    const auto& hole = settings.hole;
    const auto& frame = settings.frame;
    constexpr auto inside = static_cast<std::uint32_t>(block_side - 1);
    for (auto y = begin; y < end;) {
        const auto block = frame.row(y) & ~inside;
        Columns columns, beyond;  // `beyond` : après la zone interdite
        for (; y < end && (frame.row(y) & ~inside) == block; ++y) {
            const auto row = frame.row(y) & inside;
            const auto [first, last] = triangle.shape.columns(y);
            const auto cover = [row](Columns& output, std::int64_t left, std::int64_t right) {
                if (left >= right) return;
                output.first[row] = static_cast<std::int32_t>(left);
                output.last[row] = static_cast<std::int32_t>(right);
            };
            const auto left = std::max(first, visible.left), right = std::min(last, visible.right);
            const bool pierced = hole && y >= hole->bottom && y < hole->top;
            cover(columns, left, pierced ? std::min(right, hole->left) : right);
            if (pierced) cover(beyond, std::max(left, hole->right), right);
        }
        paint_blocks(block, columns);
        if (hole) paint_blocks(block, beyond);
    }
}

void Painter::paint_blocks(std::uint32_t row, const Columns& columns) {
    auto first = std::numeric_limits<std::int32_t>::max(), last = 0;
    for (std::size_t line = 0; line < columns.first.size(); ++line) {
        if (columns.first[line] >= columns.last[line]) continue;
        first = std::min(first, columns.first[line]);
        last = std::max(last, columns.last[line]);
    }
    for (auto x = first & -block_side; x < last; x += block_side) {
        batch_.covered = 0;
        for (std::uint32_t line = 0; line < columns.first.size(); ++line)
            batch_.covered |= row_mask(line, columns.first[line] - x, columns.last[line] - x);
        if (batch_.covered == 0) continue;
        batch_.place = settings_->frame.place(static_cast<std::uint32_t>(x), row);
        locate(x, row, columns);
        paint_batch();
    }
}

void Painter::paint_batch() {
    const auto& settings = *settings_;
    const auto& frame = settings.frame;
    interpolate_depth();

    // Les tests ne dépendent pas de la couleur : ce qui est caché n'est pas calculé.
    frame.test(batch_, tests_);
    auto alive = frame.failures_count() ? batch_.covered : tests_.passed();
    if (alive == 0) return;
    if (settings.alpha_tests || frame.writes_color()) {
        interpolate_values();
        sample_textures(alive);
        if (settings.lights) {
            const auto wanted = [&](ColorCombiner::Source light) { return settings.combiner.uses(light) ? &inputs_[light] : nullptr; };
            settings.lighting.shade(batch_, std::span{inputs_}.subspan<ColorCombiner::texture_0, DrawingSettings::texture_count>(),
                                    wanted(ColorCombiner::light_primary), wanted(ColorCombiner::light_secondary));
        }
        settings.combiner.combine(inputs_, output_);
        if (settings.alpha_tests) alive &= test_alpha();
        if (settings.fog.enabled()) settings.fog.apply(batch_, output_);
    }
    frame.write(batch_, tests_, alive, output_);
}

// Les arrondis dépendent du pixel d'où part le calcul : le premier que le triangle couvre
// dans chaque groupe de seize pixels d'une ligne.
void Painter::locate(std::int32_t x, std::uint32_t row, const Columns& columns) noexcept {
    constexpr std::int32_t group = 16;
    constexpr auto pixel = static_cast<std::int32_t>(pixel_size);
    const auto [origin_x, origin_y] = triangle_->shape.origin();
    std::array<std::int32_t, block_side> starts;
    for (std::size_t line = 0; line < starts.size(); ++line) {
        starts[line] = std::max(columns.first[line], x & -group);
        const auto y = settings_->frame.row(row + static_cast<std::uint32_t>(line));
        start_x_[line] = static_cast<float>(starts[line] * pixel + static_cast<std::int32_t>(origin_x)) / static_cast<float>(pixel_size);
        start_y_[line] = static_cast<float>(static_cast<std::int32_t>(y) * pixel + static_cast<std::int32_t>(origin_y)) / static_cast<float>(pixel_size);
    }
    for (std::size_t index = 0; index < batch_size; ++index) steps_[index] = static_cast<float>(x + lane_columns[index] - starts[lane_rows[index]]);
}

template <class Real>
void Painter::interpolate(const Plane<Real>& plane, PerFragment<Real>& output) const noexcept {
    if (plane.constant()) return output.fill(plane.origin);
    std::array<Real, block_side> starts;
    for (std::size_t line = 0; line < starts.size(); ++line) starts[line] = plane.at(static_cast<Real>(start_x_[line]), static_cast<Real>(start_y_[line]));
    for (std::size_t index = 0; index < batch_size; ++index) output[index] = starts[lane_rows[index]] + plane.across * static_cast<Real>(steps_[index]);
}

void Painter::interpolate_depth() noexcept {
    interpolate(triangle_->inverse_w, batch_.w);
    for (auto& value : batch_.w) value = 1.0F / value;
    PerFragment<double> exact;
    interpolate(triangle_->depth, exact);
    for (std::size_t index = 0; index < batch_size; ++index) batch_.depth[index] = static_cast<float>(exact[index]);
    if (settings_->depth_per_w)
        for (std::size_t index = 0; index < batch_size; ++index) batch_.depth[index] *= batch_.w[index];
    // Écrit ainsi, un NaN vaut zéro.
    for (auto& value : batch_.depth) value = std::min(std::max(0.0F, value), 1.0F);
}

void Painter::interpolate_values() noexcept {
    std::array<bool, semantic::count> constant{};
    for (std::size_t place = 0; place < settings_->used_count; ++place) {
        const auto number = settings_->used[place];
        const auto& plane = triangle_->values[number];
        auto& values = batch_.values[number];
        constant[number] = plane.constant() && triangle_->inverse_w.constant();
        if (constant[number]) {
            values.fill(plane.origin * batch_.w[0]);
            continue;
        }
        interpolate(plane, values);
        for (std::size_t index = 0; index < batch_size; ++index) values[index] *= batch_.w[index];
    }
    if (!settings_->combiner.uses(ColorCombiner::primary)) return;
    for (std::size_t channel = 0; channel < 4; ++channel) {
        const auto& values = batch_.values[semantic::color + channel];
        auto* output = inputs_[ColorCombiner::primary].channel(channel);
        if (constant[semantic::color + channel]) std::memset(output, color_byte(values[0]), batch_size);
        else for (std::size_t index = 0; index < batch_size; ++index) output[index] = color_byte(values[index]);
    }
}

void Painter::sample_textures(FragmentMask mask) {
    const auto& settings = *settings_;
    PerFragment<float> footprint{};
    for (std::size_t number = 0; number < DrawingSettings::texture_count; ++number) {
        if (!settings.reads_texture(number)) continue;
        const auto& texture = settings.textures[number];
        auto& output = inputs_[ColorCombiner::texture_0 + number];
        if (!texture.enabled()) {
            output.fill({});
            continue;
        }
        if (texture.needs_footprint()) measure_footprint(texture.coordinates(), texture.width(), texture.height(), footprint);
        texture.sample(cache_, batch_, footprint, mask, output);
    }
    if (!settings.combiner.uses(ColorCombiner::texture_3)) return;
    const auto& procedural = settings.procedural;
    if (!procedural.enabled()) return inputs_[ColorCombiner::texture_3].fill({});
    if (procedural.needs_footprint()) measure_footprint(procedural.coordinates(), procedural.width(), procedural.width(), footprint);
    procedural.sample(batch_, footprint, mask, inputs_[ColorCombiner::texture_3]);
}

// Dérivées exactes des coordonnées, qui sont des quotients de deux valeurs linéaires à
// l'écran.
void Painter::measure_footprint(std::size_t coordinates, float width, float height, PerFragment<float>& footprint) const noexcept {
    const std::array<float, 2> sizes{width, height};
    const auto& inverse_w = triangle_->inverse_w;
    for (std::size_t index = 0; index < batch_size; ++index) {
        float across = 0.0F, up = 0.0F;
        for (std::size_t axis = 0; axis < 2; ++axis) {
            const auto& plane = triangle_->values[coordinates + axis];
            const auto value = batch_.values[coordinates + axis][index];
            const auto x = (plane.across - value * inverse_w.across) * batch_.w[index] * sizes[axis];
            const auto y = (plane.up - value * inverse_w.up) * batch_.w[index] * sizes[axis];
            across += x * x;
            up += y * y;
        }
        footprint[index] = std::sqrt(std::max(across, up));
    }
}

FragmentMask Painter::test_alpha() const noexcept {
    const auto* alpha = output_.channel(3);
    const auto reference = settings_->alpha_reference;
    return compare_batch(settings_->alpha_comparison, [alpha](std::size_t index) { return alpha[index]; }, [reference](std::size_t) { return reference; });
}

} // namespace ravenemu::n3ds
