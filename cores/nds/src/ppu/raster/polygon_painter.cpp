#include "ppu/raster/polygon_painter.hpp"

#include <algorithm>

namespace ravenemu::nds {

namespace {

constexpr unsigned polygon_alpha(const geometry::Polygon& polygon) noexcept { return (polygon.attributes >> 16U) & 31U; }
constexpr unsigned texture_format(const geometry::Polygon& polygon) noexcept { return (polygon.texture >> 26U) & 7U; }

// Anticrénelage : un point opaque derrière un bord, plus proche que la couche
// du dessous, la remplace.
bool behind_edge(const CoveredPixel& covered, const RenderPixel& pixel, std::uint32_t depth) noexcept {
    return (pixel.edge || covered.coverage < full_coverage) && pixel.depth <= depth && depth < covered.below_depth;
}

// Point posé sur le tampon : remplacé, ou mêlé (DISP3DCNT bit 3) s'il est
// translucide et le point du dessous visible.
void blend(RenderPixel& pixel, const Shade& point, bool blending) noexcept {
    if (point.alpha == 31 || !blending || pixel.alpha == 0) {
        pixel.color = point.color;
        pixel.alpha = point.alpha;
        return;
    }
    for (unsigned index = 0; index < 3; ++index)
        pixel.color[index] = static_cast<std::uint8_t>((point.color[index] * (point.alpha + 1U) + pixel.color[index] * (31U - point.alpha)) / 32U);
    pixel.alpha = std::max(point.alpha, pixel.alpha);
}

} // namespace

bool translucent(const geometry::Polygon& polygon, bool textures) noexcept {
    const auto alpha = polygon_alpha(polygon);
    const auto format = textures ? texture_format(polygon) : 0U;
    return (alpha != 0 && alpha != 31) || format == 1 || format == 6;
}

PolygonPainter::PolygonPainter(const RenderFrame& frame, const geometry::Polygon& polygon, const RenderTarget& target,
                               TextureRow& texels) noexcept
    : frame_(frame), target_(target), texels_(texels) {
    const auto control = frame.display_control;
    const auto textures = (control & 1U) != 0;
    id_ = static_cast<std::uint8_t>((polygon.attributes >> 24U) & 63U);
    mode_ = static_cast<std::uint8_t>((polygon.attributes >> 4U) & 3U);
    shadow_ = mode_ == 3;
    mask_ = shadow_ && id_ == 0;
    wireframe_ = polygon_alpha(polygon) == 0;
    opaque_ = !translucent(polygon, textures);
    fog_ = (polygon.attributes & 0x8000U) != 0;
    alpha_ = static_cast<std::uint8_t>(wireframe_ ? 31U : polygon_alpha(polygon));
    equal_test_ = (polygon.attributes & 0x4000U) != 0;
    translucent_depth_ = (polygon.attributes & 0x800U) != 0;
    blending_ = (control & 8U) != 0;
    alpha_reference_ = static_cast<std::uint8_t>((control & 4U) != 0 ? frame.registers.alpha_test() : 0U);
    anti_aliasing_ = (control & 0x10U) != 0;
    // Pleine taille : fil de fer, opaque avec contours ou anticrénelage, translucide avec mélange.
    full_size_ = wireframe_ || (opaque_ ? (control & 0x30U) != 0 : blending_);
    // Pas de couverture pour une ombre, dont le pochoir ne suit que le test de profondeur.
    covering_ = opaque_ && anti_aliasing_ && !shadow_;
    textured_ = textures && texture_format(polygon) != 0;
    texels_.select(frame.vram, textured_ ? texture_view(polygon.texture, polygon.palette) : no_texture);
}

bool PolygonPainter::passes(std::uint32_t depth, const RenderPixel& pixel) const noexcept {
    return equal_test_ ? (depth + 0x200U >= pixel.depth && depth <= pixel.depth + 0x200U) : depth < pixel.depth;
}

void PolygonPainter::test_depth(const SpanPoints& points, std::size_t at) noexcept {
    const auto* const pixels = &target_.pixels[at];
    if (equal_test_) {
        for (unsigned index = 0; index < points.count; ++index) seen_[index] = passes(points.depth[index], pixels[index]) ? front : hidden;
        return;
    }
    for (unsigned index = 0; index < points.count; ++index) seen_[index] = points.depth[index] < pixels[index].depth ? front : hidden;
}

// Fil de fer (ses bords seuls), ombres et anticrénelage.
void PolygonPainter::test_special(const SpanPoints& points, std::size_t at) noexcept {
    for (unsigned index = 0; index < points.count; ++index) {
        const auto place = at + index;
        const auto& pixel = target_.pixels[place];
        seen_[index] = hidden;
        if (wireframe_ && points.edge[index] == 0) continue;
        if (shadow_ && !mask_) {  // rendu d'ombre : le pochoir lu puis vidé, un autre identifiant
            const auto masked = target_.stencil[place] != 0;
            target_.stencil[place] = 0;
            if (masked || pixel.polygon_id == id_) continue;
        }
        if (passes(points.depth[index], pixel)) {
            if (mask_) target_.stencil[place] = 1;
            else seen_[index] = front;
        } else if (covering_ && behind_edge(target_.covered[place], pixel, points.depth[index])) {
            seen_[index] = behind;
        }
    }
}

void PolygonPainter::paint(SpanPoints& points) noexcept {
    const auto at = static_cast<std::size_t>(points.y) * render_width + static_cast<std::size_t>(points.x);
    if (wireframe_ || shadow_ || covering_) test_special(points, at);
    else test_depth(points, at);
    auto begin = 0U;
    auto end = points.count;
    while (begin < end && seen_[begin] == hidden) ++begin;
    while (end > begin && seen_[end - 1] == hidden) --end;
    if (begin == end) return;
    points.interpolate(begin, end);
    texels_.read(points.s, points.t, seen_, begin, end);
    shade(points, begin, end);
    if (opaque_ && !shadow_ && !anti_aliasing_) put_opaque(points, at, begin, end);
    else put(points, at, begin, end);
}

// Couleur et alpha de chaque point : texel et couleur du sommet mêlés selon le
// mode du polygone (texture_blend.hpp).
void PolygonPainter::shade(const SpanPoints& points, unsigned begin, unsigned end) noexcept {
    if (mode_ == 0 || mode_ == 3) return modulate(points, begin, end);
    const auto highlight = (frame_.display_control & 2U) != 0;
    for (auto index = begin; index < end; ++index) {
        if (seen_[index] == hidden) continue;
        const Texel texel{expand_color(texels_.color[index]), texels_.alpha[index]};
        const std::array vertex{points.color[0][index], points.color[1][index], points.color[2][index]};
        const auto point = mode_ == 2 ? toon(texel, expand_color(frame_.registers.toon_color(vertex[0] >> 1U)), alpha_, highlight)
                                      : (textured_ ? decal(texel, vertex, alpha_) : modulation(texel, vertex, alpha_));
        for (std::size_t component = 0; component < 3; ++component) color_[component][index] = point.color[component];
        opacity_[index] = point.alpha;
    }
}

// `modulation`, par paquets.
void PolygonPainter::modulate(const SpanPoints& points, unsigned begin, unsigned end) noexcept {
    const auto expand = [](std::uint16_t five) { return static_cast<std::uint16_t>(five * 2U + (five != 0 ? 1U : 0U)); };
    const auto mix = [](std::uint16_t texture, std::uint16_t vertex) {
        return static_cast<std::uint16_t>(static_cast<std::uint16_t>((texture + 1U) * (vertex + 1U) - 1U) >> 6U);
    };
    for (unsigned component = 0; component < 3; ++component) {
        const auto shift = component * 5U;
        for (auto index = begin; index < end; ++index) {
            const auto texel = expand(static_cast<std::uint16_t>((unsigned{texels_.color[index]} >> shift) & 31U));
            color_[component][index] = static_cast<std::uint8_t>(mix(texel, points.color[component][index]));
        }
    }
    const auto alpha = expand(alpha_);
    for (auto index = begin; index < end; ++index)
        opacity_[index] = static_cast<std::uint8_t>(mix(expand(texels_.alpha[index]), alpha) >> 1U);
}

// Polygone opaque sans ombre ni anticrénelage : son alpha est 0 ou 31.
void PolygonPainter::put_opaque(const SpanPoints& points, std::size_t at, unsigned begin, unsigned end) noexcept {
    for (auto index = begin; index < end; ++index) {
        if (seen_[index] == hidden || opacity_[index] <= alpha_reference_) continue;
        auto& pixel = target_.pixels[at + index];
        pixel.color = {color_[0][index], color_[1][index], color_[2][index]};
        pixel.alpha = opacity_[index];
        pixel.depth = points.depth[index];
        pixel.polygon_id = id_;
        pixel.edge = points.edge[index] != 0;
        pixel.fog = fog_;
        target_.translucent_ids[at + index] = RenderTarget::no_translucent_id;
    }
}

void PolygonPainter::put(const SpanPoints& points, std::size_t at, unsigned begin, unsigned end) noexcept {
    for (auto index = begin; index < end; ++index) {
        const Shade point{{color_[0][index], color_[1][index], color_[2][index]}, opacity_[index]};
        if (seen_[index] == hidden || point.alpha <= alpha_reference_) continue;
        const auto place = at + index;
        auto& pixel = target_.pixels[place];
        const auto depth = points.depth[index];
        const auto edge = points.edge[index] != 0;
        if (seen_[index] == behind) {  // derrière le bord du dessus : la couche du dessous
            auto& covered = target_.covered[place];
            covered.below = point.color;
            covered.below_alpha = point.alpha;
            covered.below_depth = depth;
            continue;
        }
        if (point.alpha == 31) {
            target_.translucent_ids[place] = RenderTarget::no_translucent_id;
        } else if (!shadow_) {  // un translucide ne repasse pas sur un point de son identifiant
            if (target_.translucent_ids[place] == id_) continue;
            target_.translucent_ids[place] = id_;
        }
        // Anticrénelage : un point opaque donne sa couverture et, sur un bord,
        // passe l'ancien point dessous ; un point d'alpha 31 d'un translucide
        // recouvre le bord.
        if (covering_) {
            auto& covered = target_.covered[place];
            if (edge || points.coverage[index] < full_coverage) {
                covered.below = pixel.color;
                covered.below_alpha = pixel.alpha;
                covered.below_depth = pixel.depth;
            }
            covered.coverage = points.coverage[index];
        } else if (anti_aliasing_ && point.alpha == 31) {
            target_.covered[place].coverage = full_coverage;
        }
        blend(pixel, point, blending_);
        if (point.alpha == 31 || translucent_depth_) pixel.depth = depth;
        pixel.fog = point.alpha == 31 ? fog_ : pixel.fog && fog_;
        if (opaque_) pixel.edge = edge;
        if (opaque_ || shadow_) pixel.polygon_id = id_;
    }
}

} // namespace ravenemu::nds
