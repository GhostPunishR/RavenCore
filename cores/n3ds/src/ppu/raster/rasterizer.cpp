#include "ppu/raster/rasterizer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

// Préparations, comptées en pixels.
constexpr std::uint32_t triangle_work = 32;
constexpr std::uint32_t settings_work = 256;
// Une liste ordinaire dessine dans quelques zones. Au-delà, mieux vaut repartir de zéro
// que tenir un long registre.
constexpr std::size_t uses_limit = 64;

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
}

// --- Ordre des tracés ---

void Rasterizer::forget_textures() noexcept {
    ++texture_age_;
    drawn_.clear();
}

void Rasterizer::finish() {
    threads_.finish();
    batch_uses_.clear();
    unfinished_.clear();
    stale_ = true;
}

void Rasterizer::next_batch() {
    threads_.submit();
    batch_uses_ = uses_;
    listed_ = false;
}

void Rasterizer::read_list(const MemoryUse& list) {
    list_.clear();
    list_.add(list);
    reads_ = list_;
    check_reads();
}

void Rasterizer::begin(const MemoryUses& vertices) {
    reads_ = list_;
    reads_.add(vertices);
    check_reads();
}

void Rasterizer::check_reads() {
    // Les réglages en cours comptent parmi ces zones : ils seront relevés à nouveau.
    if (unfinished_.conflicts(reads_)) finish();
    // Ce qui obligeait à peindre triangle par triangle a pu cesser.
    if (alone_) stale_ = true;
}

bool Rasterizer::keeps_vertices() {
    if (stale_) configure();
    return !alone_;
}

void Rasterizer::configure() {
    unpaid_ = true;
    settings_.configure(registers_, log);
    uses_.clear();
    if (settings_.drawable) {
        settings_.list_uses(uses_);
        order_drawing();
    }
    listed_ = false;
    stale_ = false;
}

void Rasterizer::order_drawing() {
    // Le programme peut relire comme texture l'image qu'il vient de dessiner.
    const bool redrawn = drawn_.conflicts(uses_);
    alone_ = uses_.conflicts_within() || uses_.conflicts(reads_);
    if (alone_ || unfinished_.size() >= uses_limit) finish();
    else if (redrawn || batch_uses_.conflicts(uses_)) next_batch();
    if (alone_ || redrawn || drawn_.size() >= uses_limit) forget_textures();
    batch_uses_.add(uses_);
    unfinished_.add_written(uses_);
    drawn_.add_written(uses_);
}

// --- Triangles ---

void Rasterizer::triangle(const Vertex& a, const Vertex& b, const Vertex& c) {
    if (stale_) configure();
    // Compté au premier triangle, que les réglages aient été relevés d'avance ou non.
    if (std::exchange(unpaid_, false)) budget_.spend(settings_work);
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
    // Le travail se compte ici et non en peignant : il ne dépend pas de l'avance des fils.
    const auto rows = static_cast<std::uint64_t>(prepared.end - prepared.begin);
    const auto columns = static_cast<std::uint64_t>(std::max<std::int64_t>(settings_.visible.right - settings_.visible.left, 0));
    const auto surface = static_cast<std::uint64_t>(std::abs(area) / (2 * pixel_size * pixel_size));
    const auto work = rows + std::min(surface, rows * columns);
    budget_.spend(work);

    const Gradients gradients{a, second, third};
    prepared.inverse_w = gradients.plane<float>([](const ScreenVertex& vertex) { return vertex.inverse_w; });
    prepared.depth = gradients.plane<double>([](const ScreenVertex& vertex) { return vertex.depth; });
    for (std::size_t place = 0; place < settings_.used_count; ++place) {
        const auto number = settings_.used[place];
        prepared.values[number] = gradients.plane<float>([number](const ScreenVertex& vertex) { return (*vertex.vertex)[number] * vertex.inverse_w; });
    }
    paint(work);
}

void Rasterizer::paint(std::uint64_t work) {
    if (alone_) return threads_.paint_now(settings_, prepared_, texture_age_);
    if (!listed_ && !threads_.batch().takes_settings()) next_batch();
    auto& batch = threads_.batch();
    batch.texture_age = texture_age_;
    if (!listed_) batch.add(settings_);
    listed_ = true;
    batch.add(prepared_, triangle_work + work);
    if (batch.full() || threads_.ready()) next_batch();
}

} // namespace ravenemu::n3ds
