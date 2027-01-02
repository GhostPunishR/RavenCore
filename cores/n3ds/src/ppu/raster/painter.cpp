#include "ppu/raster/painter.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace ravenemu::n3ds {

namespace {

[[nodiscard]] std::uint8_t color_byte(float value) noexcept {
    return static_cast<std::uint8_t>(std::min(std::max(value, 0.0F), 1.0F) * 255.0F + 0.5F);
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
    for (auto row = begin; row < end; ++row) {
        const auto [first, last] = triangle.shape.columns(row);
        const auto left = std::max(first, visible.left), right = std::min(last, visible.right);
        if (!hole || row < hole->bottom || row >= hole->top) {
            paint_columns(row, left, right);
            continue;
        }
        paint_columns(row, left, std::min(right, hole->left));
        paint_columns(row, std::max(left, hole->right), right);
    }
}

void Painter::paint_columns(std::int64_t row, std::int64_t first, std::int64_t last) {
    constexpr auto size = static_cast<std::int64_t>(batch_size);
    while (first < last) {
        // Les lots suivent les pavés de l'image.
        const auto end = std::min(last, (first / size + 1) * size);
        paint_batch(row, first, static_cast<std::uint32_t>(end - first));
        first = end;
    }
}

void Painter::paint_batch(std::int64_t row, std::int64_t first, std::uint32_t count) {
    const auto& settings = *settings_;
    const auto& frame = settings.frame;
    batch_.count = count;
    for (std::uint32_t index = 0; index < count; ++index)
        batch_.place[index] = frame.place(static_cast<std::uint32_t>(first) + index, static_cast<std::uint32_t>(row));
    interpolate_depth(row, first);

    // Les tests ne dépendent pas de la couleur : ce qui est caché n'est pas calculé.
    frame.test(batch_, tests_);
    const auto all = (FragmentMask{1} << count) - 1U;
    auto alive = frame.failures_count() ? all : tests_.passed();
    if (alive == 0) return;
    if (settings.alpha_tests || frame.writes_color()) {
        interpolate_values(row, first);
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

void Painter::interpolate_depth(std::int64_t row, std::int64_t first) noexcept {
    const auto& depth = triangle_->depth;
    const auto& inverse_w = triangle_->inverse_w;
    const auto [x, y] = triangle_->shape.offset<double>(first, row);
    const auto start = depth.at(x, y);
    const auto inverse = inverse_w.at(static_cast<float>(x), static_cast<float>(y));
    for (std::size_t index = 0; index < batch_size; ++index)
        batch_.w[index] = 1.0F / (inverse + inverse_w.across * static_cast<float>(static_cast<int>(index)));
    for (std::size_t index = 0; index < batch_size; ++index)
        batch_.depth[index] = static_cast<float>(start + depth.across * static_cast<double>(static_cast<int>(index)));
    if (settings_->depth_per_w)
        for (std::size_t index = 0; index < batch_size; ++index) batch_.depth[index] *= batch_.w[index];
    for (auto& value : batch_.depth) value = std::min(std::max(value, 0.0F), 1.0F);
}

void Painter::interpolate_values(std::int64_t row, std::int64_t first) noexcept {
    const auto [x, y] = triangle_->shape.offset<float>(first, row);
    for (std::size_t place = 0; place < settings_->used_count; ++place) {
        const auto number = settings_->used[place];
        const auto& plane = triangle_->values[number];
        const auto start = plane.at(x, y);
        auto& values = batch_.values[number];
        for (std::size_t index = 0; index < batch_size; ++index)
            values[index] = (start + plane.across * static_cast<float>(static_cast<int>(index))) * batch_.w[index];
    }
    if (!settings_->combiner.uses(ColorCombiner::primary)) return;
    for (std::size_t channel = 0; channel < 4; ++channel) {
        const auto& values = batch_.values[semantic::color + channel];
        auto* output = inputs_[ColorCombiner::primary].channel(channel);
        for (std::size_t index = 0; index < batch_size; ++index) output[index] = color_byte(values[index]);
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
    return compare_batch(settings_->alpha_comparison, batch_.count, [alpha](std::uint32_t index) { return alpha[index]; },
                         [reference](std::uint32_t) { return reference; });
}

} // namespace ravenemu::n3ds
