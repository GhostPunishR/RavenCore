#include "ppu/raster/rasterizer.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::uint32_t triangle_work = 32;  // préparation d'un triangle, en pixels

} // namespace

void Rasterizer::write(std::uint32_t number, std::uint32_t value) {
    if (number >= reg::vertex_base) return;
    stale_ = true;
    if (number >= reg::fog_data && number < reg::fog_data + 8U) {
        // Le rang avance tout seul ; `write` ne reçoit que la valeur écrite.
        settings_.fog.write_table(registers_[reg::fog_index], value);
        return;
    }
    if (number >= reg::procedural_data && number < reg::procedural_data + 8U)
        return settings_.procedural.write_table(registers_[reg::procedural_index], value);
    if (number >= reg::lighting_data && number < reg::lighting_data + 8U) return settings_.lighting.write_table(registers_[reg::lighting_index], value);
    if (number == reg::texture_config && (value >> 16U & 1U) != 0) forget_textures();
    // Le programme peut relire comme texture l'image qu'il vient de dessiner.
    if (number == reg::buffer_write_back || number == reg::buffer_forget) forget_textures();
}

void Rasterizer::triangle(const Vertex& a, const Vertex& b, const Vertex& c) {
    if (stale_) {
        stale_ = false;
        settings_.configure(registers_, log);
    }
    if (!settings_.drawable || budget_.spent()) return;
    budget_.spend(triangle_work);
    if (!settings_.flat && !settings_.lights) return draw_polygon(clipper_.clip(a, b, c, settings_.clip_plane));
    std::array vertices{a, b, c};
    // Une seule couleur, celle du dernier sommet.
    if (settings_.flat)
        for (std::size_t channel = 0; channel < 4; ++channel)
            vertices[0][semantic::color + channel] = vertices[1][semantic::color + channel] = c[semantic::color + channel];
    // Un quaternion et son opposé donnent la même orientation : celui de chaque sommet
    // prend le signe qui le rapproche du premier, pour que le chemin entre eux soit court.
    if (settings_.lights)
        for (auto* vertex : {&vertices[1], &vertices[2]}) {
            float likeness = 0.0F;
            for (auto number = semantic::normal_frame; number < semantic::normal_frame + 4U; ++number) likeness += a[number] * (*vertex)[number];
            if (likeness < 0.0F)
                for (auto number = semantic::normal_frame; number < semantic::normal_frame + 4U; ++number) (*vertex)[number] = -(*vertex)[number];
        }
    draw_polygon(clipper_.clip(vertices[0], vertices[1], vertices[2], settings_.clip_plane));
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
    const auto x = (vertex[semantic::position] * inverse_w + 1.0F) * settings_.scale_x + settings_.offset_x;
    const auto y = (vertex[semantic::position + 1U] * inverse_w + 1.0F) * settings_.scale_y + settings_.offset_y;
    // Écrit ainsi, un infini et un NaN sont refusés aussi.
    constexpr float limit = 16384.0F;
    if (!(std::fabs(x) < limit && std::fabs(y) < limit && inverse_w < 1.0e30F)) return false;
    output = {std::llround(x * static_cast<float>(pixel_size)), std::llround(y * static_cast<float>(pixel_size)), inverse_w,
              static_cast<double>(vertex[semantic::position + 2U]) * inverse_w * settings_.depth_scale + settings_.depth_offset, &vertex};
    return true;
}

void Rasterizer::draw(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c) {
    using Culling = DrawingSettings::Culling;
    const auto area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (area == 0 || settings_.culling == (area > 0 ? Culling::front : Culling::back)) return;
    const auto& second = area > 0 ? b : c;
    const auto& third = area > 0 ? c : b;
    auto& prepared = prepared_;
    prepared.shape = Triangle{a, second, third};
    const auto [first_row, last_row] = prepared.shape.rows();
    prepared.begin = std::max(first_row, settings_.visible.bottom);
    prepared.end = std::min(last_row, settings_.visible.top);
    if (prepared.begin >= prepared.end) return;
    budget_.spend(static_cast<std::uint64_t>(prepared.end - prepared.begin));

    const Gradients gradients{a, second, third};
    prepared.inverse_w = gradients.plane<float>([](const ScreenVertex& vertex) { return vertex.inverse_w; });
    prepared.depth = gradients.plane<double>([](const ScreenVertex& vertex) { return vertex.depth; });
    for (std::size_t place = 0; place < settings_.used_count; ++place) {
        const auto number = settings_.used[place];
        prepared.values[number] = gradients.plane<float>([number](const ScreenVertex& vertex) { return (*vertex.vertex)[number] * vertex.inverse_w; });
    }
    painter_.paint(settings_, prepared, prepared.begin, prepared.end);
}

} // namespace ravenemu::n3ds
