#include "ppu/raster/renderer.hpp"

#include "ppu/raster/anti_aliasing.hpp"
#include "ppu/raster/edge_marking.hpp"
#include "ppu/raster/fog.hpp"
#include "ppu/raster/polygon_painter.hpp"
#include "ppu/raster/polygon_rows.hpp"
#include "ppu/raster/texture_sampler.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace ravenemu::nds {

namespace {

// Clé du tri par Y : ligne du haut, puis ligne du bas (ligne = 192 - y).
std::pair<int, int> rows(const geometry::PolygonRam& ram, const geometry::Polygon& polygon) noexcept {
    int low = 1 << 30;
    int high = -(1 << 30);
    for (unsigned index = 0; index < polygon.count; ++index) {
        const auto y = ram.vertices[polygon.vertices[index]].screen_y;
        low = std::min(low, y);
        high = std::max(high, y);
    }
    return {192 - high, 192 - low};
}

} // namespace

void Renderer::clear(const Frame& frame, unsigned row_begin, unsigned row_end) noexcept {
    const auto color = frame.registers.clear_color();
    Pixel pixel;
    pixel.color = expand_color(color);
    pixel.alpha = static_cast<std::uint8_t>((color >> 16U) & 31U);
    pixel.polygon_id = static_cast<std::uint8_t>((color >> 24U) & 63U);
    pixel.depth = expand_depth(frame.registers.clear_depth());
    pixel.fog = (color & 0x8000U) != 0;
    std::fill(pixels_.begin() + row_begin * width, pixels_.begin() + row_end * width, pixel);
    std::fill(stencil_.begin() + row_begin * width, stencil_.begin() + row_end * width, std::uint8_t{0});
    std::fill(translucent_ids_.begin() + row_begin * width, translucent_ids_.begin() + row_end * width, RenderTarget::no_translucent_id);
    if ((frame.display_control & 0x10U) != 0) std::fill_n(covered_.data() + row_begin * width, (row_end - row_begin) * width, CoveredPixel{});
    if ((frame.display_control & 0x4000U) == 0) return;
    // Plan arrière en bitmap : couleur dans l'emplacement 2, profondeur dans le 3.
    const auto offset = frame.registers.word(0x354) >> 16U;  // CLRIMAGE_OFFSET
    for (unsigned y = row_begin; y < row_end; ++y)
        for (unsigned x = 0; x < width; ++x) {
            const auto index = (((y + (offset >> 8U)) & 255U) << 8U) | ((x + offset) & 255U);
            const auto rear_color = frame.vram.read(Vram::texture, 0x4'0000U + index * 2, 2);
            auto& target = pixels_[y * width + x];
            target.color = expand_color(rear_color);
            target.alpha = static_cast<std::uint8_t>((rear_color & 0x8000U) != 0 ? 31 : 0);
            const auto rear_depth = frame.vram.read(Vram::texture, 0x6'0000U + index * 2, 2);
            target.depth = expand_depth(rear_depth & 0x7fffU);
            target.fog = (rear_depth & 0x8000U) != 0;
        }
}

void Renderer::begin(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers, const Vram& vram) {
    ++image_;
    ram_ = &ram;
    frame_.emplace(Frame{vram, registers, display_control});
    drawn_ = 0;
    finished_ = 0;
    if ((display_control & 0x10U) != 0 && covered_.empty()) covered_.resize(width * height);
    const auto textures = (display_control & 1U) != 0;
    order_.clear();
    translucents_.clear();
    for (const auto& polygon : ram.polygons) {
        const auto [top, bottom] = rows(ram, polygon);
        const Entry entry{&polygon, std::clamp(top, 0, static_cast<int>(height) - 1), std::clamp(bottom, 0, static_cast<int>(height) - 1)};
        if (translucent(polygon, textures)) translucents_.push_back({{top, bottom}, entry});
        else order_.push_back(entry);
    }
    if ((ram.swap_parameters & 1U) == 0)
        std::stable_sort(translucents_.begin(), translucents_.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& translucent_entry : translucents_) order_.push_back(translucent_entry.second);
}

unsigned Renderer::advance(unsigned end) {
    end = std::min(end, height);
    if (end > drawn_) {
        trace(tracer_, drawn_, end);
        drawn_ = end;
    }
    return finish(drawn_);
}

void Renderer::trace(Tracer& tracer, unsigned row_begin, unsigned row_end) {
    if (tracer.image_ != image_) {
        tracer.rows_.assign(order_.size(), std::nullopt);
        tracer.image_ = image_;
    }
    clear(*frame_, row_begin, row_end);
    for (std::size_t index = 0; index < order_.size(); ++index) {
        const auto& entry = order_[index];
        if (entry.bottom >= static_cast<int>(row_begin) && entry.top < static_cast<int>(row_end))
            draw(entry, tracer, tracer.rows_[index], row_begin, row_end);
    }
}

unsigned Renderer::finish(unsigned traced) {
    const auto& frame = *frame_;
    // Les contours d'une ligne lisent la suivante : elle attend que celle-ci soit tracée.
    const auto ready = traced == height ? height : std::max(traced, 1U) - 1U;
    if (ready > finished_) {
        const auto anti_aliasing = (frame.display_control & 0x10U) != 0;
        if ((frame.display_control & 0x20U) != 0)
            mark_edges(pixels_, frame.registers, finished_, ready, anti_aliasing ? std::span<CoveredPixel>{covered_} : std::span<CoveredPixel>{});
        if (anti_aliasing) anti_alias(pixels_, std::span<const CoveredPixel, width * height>{covered_.data(), width * height}, finished_, ready);
        if ((frame.display_control & 0x80U) != 0) apply_fog(pixels_, frame.registers, frame.display_control, finished_, ready);
        finished_ = ready;
    }
    return finished_;
}

void Renderer::draw(const Entry& entry, Tracer& tracer, std::optional<OutlineRows>& rows, unsigned row_begin, unsigned row_end) {
    const RenderTarget target{pixels_, stencil_, translucent_ids_, covered_};
    PolygonPainter painter{*frame_, *entry.polygon, target, tracer.texels_};
    const PolygonOutline outline{*ram_, *entry.polygon, painter.full_size()};
    if (!rows) rows = outline.rows();
    const RasterMode mode{(ram_->swap_parameters & 2U) != 0, painter.covering()};
    each_row(outline, *rows, mode, static_cast<int>(row_begin), static_cast<int>(row_end), tracer.points_,
             [&](SpanPoints& points) { painter.paint(points); });
}

void Renderer::line(unsigned row, std::span<std::uint16_t, width> out, std::span<std::uint8_t, width> alpha) const noexcept {
    line(row, out);
    for (unsigned x = 0; x < width; ++x) alpha[x] = pixels_[row * width + x].alpha;
}

void Renderer::line(unsigned row, std::span<std::uint16_t, width> out) const noexcept {
    for (unsigned x = 0; x < width; ++x) {
        const auto& pixel = pixels_[row * width + x];
        if (pixel.alpha == 0) {
            out[x] = transparent;
            continue;
        }
        out[x] = static_cast<std::uint16_t>((pixel.color[0] >> 1U) | ((pixel.color[1] >> 1U) << 5U) | ((pixel.color[2] >> 1U) << 10U));
    }
}

} // namespace ravenemu::nds
