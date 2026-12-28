#include "ppu/raster/rasterizer.hpp"

#include "ppu/small_float.hpp"

#include <algorithm>
#include <cmath>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::uint32_t triangle_work = 32;  // préparation d'un triangle, en pixels

[[nodiscard]] constexpr std::int64_t signed_position(std::uint32_t value) noexcept {
    return static_cast<std::int32_t>(value << 22U) >> 22;
}
[[nodiscard]] std::uint8_t color_byte(float value) noexcept {
    return static_cast<std::uint8_t>(std::min(std::max(value, 0.0F), 1.0F) * 255.0F + 0.5F);
}

} // namespace

void Rasterizer::write(std::uint32_t number, std::uint32_t value) {
    if (number >= reg::vertex_base) return;
    stale_ = true;
    if (number >= reg::fog_data && number < reg::fog_data + 8U) {
        // Le rang avance tout seul ; `write` ne reçoit que la valeur écrite.
        fog_.write_table(registers_[reg::fog_index], value);
        return;
    }
    if (number >= reg::procedural_data && number < reg::procedural_data + 8U) return procedural_.write_table(registers_[reg::procedural_index], value);
    if (number >= reg::lighting_data && number < reg::lighting_data + 8U) return lighting_.write_table(registers_[reg::lighting_index], value);
    if (number == reg::texture_config && (value >> 16U & 1U) != 0) cache_.invalidate();
    // Le programme peut relire comme texture l'image qu'il vient de dessiner.
    if (number == reg::buffer_write_back || number == reg::buffer_forget) cache_.invalidate();
}

// --- Réglages ---

void Rasterizer::configure() {
    stale_ = false;
    combiner_.configure(registers_);
    fog_.configure(registers_);
    const auto alpha = registers_[reg::alpha_test];
    alpha_tests_ = (alpha & 1U) != 0;
    alpha_comparison_ = static_cast<Comparison>(alpha >> 4U & 7U);
    alpha_reference_ = static_cast<std::uint8_t>(alpha >> 8U);

    lighting_.configure(registers_);
    lights_ = lighting_.enabled() && (combiner_.uses(ColorCombiner::light_primary) || combiner_.uses(ColorCombiner::light_secondary));
    procedural_.configure(registers_);

    std::array<bool, semantic::count> needed{};
    const auto need = [&](std::size_t first, std::size_t count) { std::fill_n(needed.begin() + static_cast<std::ptrdiff_t>(first), count, true); };
    if (combiner_.uses(ColorCombiner::primary)) need(semantic::color, 4);
    for (std::uint32_t number = 0; number < texture_count; ++number) {
        auto& texture = textures_[number];
        texture.configure(registers_, number);
        if (!texture.enabled() || !reads_texture(number)) continue;
        need(texture.coordinates(), 2);
        if (texture.type() != TextureUnit::Type::flat) need(semantic::texture_0_depth, 1);
    }
    if (procedural_.enabled() && combiner_.uses(ColorCombiner::texture_3)) need(procedural_.coordinates(), 2);
    if (lights_) {
        need(semantic::normal_frame, 4);
        need(semantic::view, 3);
    }
    used_count_ = 0;
    for (std::size_t number = 0; number < needed.size(); ++number)
        if (needed[number]) used_[used_count_++] = static_cast<std::uint8_t>(number);

    const auto operation = registers_[reg::color_operation] & 3U;
    drawable_ = operation == 0 && frame_.configure(registers_);
    if (log && operation != 0) log(operation == 1 ? "PICA200 : gaz non pris en charge" : "PICA200 : ombres non prises en charge");
    if (log && operation == 0 && !drawable_) log("PICA200 : image à dessiner hors de la mémoire");
    if (drawable_) configure_view();
    if (!lights_) {
        inputs_[ColorCombiner::light_primary].fill({});
        inputs_[ColorCombiner::light_secondary].fill({});
    }
}

void Rasterizer::configure_view() {
    flat_ = (registers_[reg::flat_color] & 1U) != 0;
    const auto culling = registers_[reg::culling] & 3U;
    culling_ = culling == 1 ? Culling::front : culling == 2 ? Culling::back : Culling::none;
    scale_x_ = float24(registers_[reg::viewport_width]);
    scale_y_ = float24(registers_[reg::viewport_height]);
    const auto position = registers_[reg::viewport_position];
    offset_x_ = static_cast<float>(signed_position(position));
    offset_y_ = static_cast<float>(signed_position(position >> 16U));
    depth_scale_ = float24(registers_[reg::depth_scale]);
    depth_offset_ = float24(registers_[reg::depth_offset]);
    depth_per_w_ = (registers_[reg::depth_per_pixel] & 1U) == 0;
    clip_plane_.reset();
    if ((registers_[reg::clip_enable] & 1U) != 0) {
        const auto* plane = &registers_[reg::clip_plane];
        clip_plane_ = ClipPlane{float24(plane[0]), float24(plane[1]), float24(plane[2]), float24(plane[3])};
    }

    visible_ = {0, 0, frame_.width(), frame_.height()};
    hole_.reset();
    const auto begin = registers_[reg::scissor_begin], end = registers_[reg::scissor_end];
    const Rectangle scissor{begin & 0x3ffU, begin >> 16U & 0x3ffU, (end & 0x3ffU) + 1, (end >> 16U & 0x3ffU) + 1};
    switch (registers_[reg::scissor_mode] & 3U) {
    case 1: hole_ = scissor; break;
    case 3:
        visible_ = {scissor.left, scissor.bottom, std::min(visible_.right, scissor.right), std::min(visible_.top, scissor.top)};
        break;
    default: break;
    }
}

// --- Triangles ---

void Rasterizer::triangle(const Vertex& a, const Vertex& b, const Vertex& c) {
    if (stale_) configure();
    if (!drawable_ || budget_.spent()) return;
    budget_.spend(triangle_work);
    if (!flat_ && !lights_) return draw_polygon(clipper_.clip(a, b, c, clip_plane_));
    std::array vertices{a, b, c};
    // Une seule couleur, celle du dernier sommet.
    if (flat_)
        for (std::size_t channel = 0; channel < 4; ++channel)
            vertices[0][semantic::color + channel] = vertices[1][semantic::color + channel] = c[semantic::color + channel];
    // Un quaternion et son opposé donnent la même orientation : celui de chaque sommet
    // prend le signe qui le rapproche du premier, pour que le chemin entre eux soit court.
    if (lights_)
        for (auto* vertex : {&vertices[1], &vertices[2]}) {
            float likeness = 0.0F;
            for (auto number = semantic::normal_frame; number < semantic::normal_frame + 4U; ++number) likeness += a[number] * (*vertex)[number];
            if (likeness < 0.0F)
                for (auto number = semantic::normal_frame; number < semantic::normal_frame + 4U; ++number) (*vertex)[number] = -(*vertex)[number];
        }
    draw_polygon(clipper_.clip(vertices[0], vertices[1], vertices[2], clip_plane_));
}

void Rasterizer::draw_polygon(std::span<const Vertex> polygon) {
    if (polygon.size() < 3) return;
    std::array<ScreenVertex, Clipper::vertex_limit> screen{};
    for (std::size_t index = 0; index < polygon.size(); ++index)
        if (!project(polygon[index], screen[index])) return;
    for (std::size_t index = 2; index < polygon.size(); ++index) draw(screen[0], screen[index - 1U], screen[index]);
}

bool Rasterizer::project(const Vertex& vertex, ScreenVertex& output) const noexcept {
    const auto inverse_w = 1.0F / vertex[semantic::position + 3U];
    const auto x = (vertex[semantic::position] * inverse_w + 1.0F) * scale_x_ + offset_x_;
    const auto y = (vertex[semantic::position + 1U] * inverse_w + 1.0F) * scale_y_ + offset_y_;
    // Écrit ainsi, un infini et un NaN sont refusés aussi.
    constexpr float limit = 16384.0F;
    if (!(std::fabs(x) < limit && std::fabs(y) < limit && inverse_w < 1.0e30F)) return false;
    output = {std::llround(x * static_cast<float>(pixel_size)), std::llround(y * static_cast<float>(pixel_size)), inverse_w,
              static_cast<double>(vertex[semantic::position + 2U]) * inverse_w * depth_scale_ + depth_offset_, &vertex};
    return true;
}

void Rasterizer::draw(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) {
    const auto area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (area == 0 || culling_ == (area > 0 ? Culling::front : Culling::back)) return;
    const Triangle triangle = area > 0 ? Triangle{a, b, c} : Triangle{a, c, b};
    const auto [first_row, last_row] = triangle.rows();
    const auto begin = std::max(first_row, visible_.bottom), end = std::min(last_row, visible_.top);
    if (begin >= end) return;
    budget_.spend(static_cast<std::uint64_t>(end - begin));

    triangle_ = &triangle;
    inverse_w_ = triangle.plane<float>([](const ScreenVertex& vertex) { return vertex.inverse_w; });
    depth_ = triangle.plane<double>([](const ScreenVertex& vertex) { return vertex.depth; });
    for (std::size_t place = 0; place < used_count_; ++place) {
        const auto number = used_[place];
        planes_[number] = triangle.plane<float>([number](const ScreenVertex& vertex) { return (*vertex.vertex)[number] * vertex.inverse_w; });
    }
    for (auto row = begin; row < end; ++row) {
        const auto [first, last] = triangle.columns(row);
        const auto left = std::max(first, visible_.left), right = std::min(last, visible_.right);
        if (!hole_ || row < hole_->bottom || row >= hole_->top) {
            draw_columns(row, left, right);
            continue;
        }
        draw_columns(row, left, std::min(right, hole_->left));
        draw_columns(row, std::max(left, hole_->right), right);
    }
}

void Rasterizer::draw_columns(std::int64_t row, std::int64_t first, std::int64_t last) {
    constexpr auto size = static_cast<std::int64_t>(batch_size);
    while (first < last) {
        // Les lots suivent les pavés de l'image.
        const auto end = std::min(last, (first / size + 1) * size);
        draw_batch(row, first, static_cast<std::uint32_t>(end - first));
        first = end;
    }
}

// --- Lots de pixels ---

void Rasterizer::draw_batch(std::int64_t row, std::int64_t first, std::uint32_t count) {
    budget_.spend(count);
    batch_.count = count;
    for (std::uint32_t index = 0; index < count; ++index)
        batch_.place[index] = frame_.place(static_cast<std::uint32_t>(first) + index, static_cast<std::uint32_t>(row));
    interpolate(row, first);

    // Les tests ne dépendent pas de la couleur : ce qui est caché n'est pas calculé.
    frame_.test(batch_, tests_);
    const auto all = (FragmentMask{1} << count) - 1U;
    auto alive = frame_.failures_count() ? all : tests_.passed();
    if (alive == 0) return;
    if (alpha_tests_ || frame_.writes_color()) {
        for (std::size_t place = 0; place < used_count_; ++place) {
            const auto number = used_[place];
            const auto [x, y] = triangle_->offset<float>(first, row);
            const auto start = planes_[number].at(x, y);
            auto& values = batch_.values[number];
            for (std::size_t index = 0; index < batch_size; ++index)
                values[index] = (start + planes_[number].across * static_cast<float>(static_cast<int>(index))) * batch_.w[index];
        }
        if (combiner_.uses(ColorCombiner::primary))
            for (std::size_t channel = 0; channel < 4; ++channel) {
                const auto& values = batch_.values[semantic::color + channel];
                auto* output = inputs_[ColorCombiner::primary].channel(channel);
                for (std::size_t index = 0; index < batch_size; ++index) output[index] = color_byte(values[index]);
            }
        sample_textures(alive);
        if (lights_)
            lighting_.shade(batch_, std::span{inputs_}.subspan<ColorCombiner::texture_0, texture_count>(), inputs_[ColorCombiner::light_primary],
                            inputs_[ColorCombiner::light_secondary]);
        combiner_.combine(inputs_, output_);
        if (alpha_tests_) alive &= test_alpha();
        if (fog_.enabled()) fog_.apply(batch_, output_);
    }
    frame_.write(batch_, tests_, alive, output_);
}

void Rasterizer::interpolate(std::int64_t row, std::int64_t first) noexcept {
    const auto [x, y] = triangle_->offset<double>(first, row);
    const auto start = depth_.at(x, y);
    const auto inverse = inverse_w_.at(static_cast<float>(x), static_cast<float>(y));
    for (std::size_t index = 0; index < batch_size; ++index)
        batch_.w[index] = 1.0F / (inverse + inverse_w_.across * static_cast<float>(static_cast<int>(index)));
    for (std::size_t index = 0; index < batch_size; ++index)
        batch_.depth[index] = static_cast<float>(start + depth_.across * static_cast<double>(static_cast<int>(index)));
    if (depth_per_w_)
        for (std::size_t index = 0; index < batch_size; ++index) batch_.depth[index] *= batch_.w[index];
    for (auto& depth : batch_.depth) depth = std::min(std::max(depth, 0.0F), 1.0F);
}

void Rasterizer::sample_textures(FragmentMask mask) {
    PerFragment<float> footprint{};
    for (std::size_t number = 0; number < texture_count; ++number) {
        if (!reads_texture(number)) continue;
        const auto& texture = textures_[number];
        auto& output = inputs_[ColorCombiner::texture_0 + number];
        if (!texture.enabled()) {
            output.fill({});
            continue;
        }
        if (texture.needs_footprint()) measure_footprint(texture.coordinates(), texture.width(), texture.height(), footprint);
        texture.sample(cache_, batch_, footprint, mask, output);
    }
    if (!combiner_.uses(ColorCombiner::texture_3)) return;
    if (!procedural_.enabled()) return inputs_[ColorCombiner::texture_3].fill({});
    if (procedural_.needs_footprint()) measure_footprint(procedural_.coordinates(), procedural_.width(), procedural_.width(), footprint);
    procedural_.sample(batch_, footprint, mask, inputs_[ColorCombiner::texture_3]);
}

// Dérivées exactes des coordonnées, qui sont des quotients de deux valeurs linéaires à
// l'écran.
void Rasterizer::measure_footprint(std::size_t coordinates, float width, float height, PerFragment<float>& footprint) const noexcept {
    const std::array<float, 2> sizes{width, height};
    for (std::size_t index = 0; index < batch_size; ++index) {
        float across = 0.0F, up = 0.0F;
        for (std::size_t axis = 0; axis < 2; ++axis) {
            const auto& plane = planes_[coordinates + axis];
            const auto value = batch_.values[coordinates + axis][index];
            const auto x = (plane.across - value * inverse_w_.across) * batch_.w[index] * sizes[axis];
            const auto y = (plane.up - value * inverse_w_.up) * batch_.w[index] * sizes[axis];
            across += x * x;
            up += y * y;
        }
        footprint[index] = std::sqrt(std::max(across, up));
    }
}

FragmentMask Rasterizer::test_alpha() const noexcept {
    const auto* alpha = output_.channel(3);
    return compare_batch(alpha_comparison_, batch_.count, [alpha](std::uint32_t index) { return alpha[index]; },
                         [this](std::uint32_t) { return alpha_reference_; });
}

} // namespace ravenemu::n3ds
