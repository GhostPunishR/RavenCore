#include "ppu/raster/renderer.hpp"

#include "ppu/raster/anti_aliasing.hpp"
#include "ppu/raster/edge_marking.hpp"
#include "ppu/raster/fog.hpp"
#include "ppu/raster/rasterizer.hpp"
#include "ppu/raster/texture_blend.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace ravenemu::nds {

namespace {

constexpr unsigned polygon_alpha(const geometry::Polygon& polygon) noexcept { return (polygon.attributes >> 16U) & 31U; }
constexpr unsigned texture_format(const geometry::Polygon& polygon) noexcept { return (polygon.texture >> 26U) & 7U; }

// Tracé avec les translucides : alpha de 1 à 30, ou texture A3I5 ou A5I3.
constexpr bool translucent(const geometry::Polygon& polygon, bool textures) noexcept {
    const auto alpha = polygon_alpha(polygon);
    const auto format = textures ? texture_format(polygon) : 0U;
    return (alpha != 0 && alpha != 31) || format == 1 || format == 6;
}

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

bool depth_passes(const Fragment& fragment, const Renderer::Pixel& pixel, bool equal_test) noexcept {
    return equal_test ? (fragment.depth + 0x200U >= pixel.depth && fragment.depth <= pixel.depth + 0x200U) : fragment.depth < pixel.depth;
}

// Anticrénelage : un point opaque derrière un bord, plus proche que la couche
// du dessous, la remplace.
bool behind_edge(const CoveredPixel& covered, const Renderer::Pixel& pixel, std::uint32_t depth) noexcept {
    return (pixel.edge || covered.coverage < full_coverage) && pixel.depth <= depth && depth < covered.below_depth;
}

// Anticrénelage, avant de poser le point : un point opaque donne sa
// couverture et, sur un bord, passe l'ancien point dessous ; un point d'alpha
// 31 d'un translucide recouvre le bord.
void cover(CoveredPixel& covered, const Renderer::Pixel& pixel, const Fragment& fragment, bool covering, unsigned alpha) noexcept {
    if (!covering) {
        if (alpha == 31) covered.coverage = full_coverage;
        return;
    }
    if (fragment.edge || fragment.coverage < full_coverage) {
        covered.below = pixel.color;
        covered.below_alpha = pixel.alpha;
        covered.below_depth = pixel.depth;
    }
    covered.coverage = fragment.coverage;
}

// Point posé sur le tampon : remplacé, ou mêlé (DISP3DCNT bit 3) s'il est
// translucide et le point du dessous visible.
void blend(Renderer::Pixel& pixel, const Shade& point, bool blending) noexcept {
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
    std::fill(translucent_ids_.begin() + row_begin * width, translucent_ids_.begin() + row_end * width, no_translucent_id);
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
    const auto& frame = *frame_;
    end = std::min(end, height);
    if (end > drawn_) {
        clear(frame, drawn_, end);
        for (const auto& entry : order_)
            if (entry.bottom >= static_cast<int>(drawn_) && entry.top < static_cast<int>(end)) draw(*ram_, *entry.polygon, frame, drawn_, end);
        drawn_ = end;
    }
    // Les contours d'une ligne lisent la suivante : elle attend que celle-ci soit tracée.
    const auto ready = drawn_ == height ? height : std::max(drawn_, 1U) - 1U;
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

// Couleur et alpha d'un point : texel et couleur du sommet mêlés selon le
// mode du polygone (texture_blend.hpp).
Shade Renderer::shade(const geometry::Polygon& polygon, const Fragment& fragment, unsigned alpha, const Frame& frame,
                      const Texel* sampled) noexcept {
    const auto mode = (polygon.attributes >> 4U) & 3U;
    const auto textured = sampled != nullptr;
    const auto texel = textured ? *sampled : Texel{{63, 63, 63}, 31};
    if (mode == 1 && textured) return decal(texel, fragment.color, alpha);
    if (mode == 2) {
        const auto table = expand_color(frame.registers.toon_color(fragment.color[0] >> 1U));
        return toon(texel, table, alpha, (frame.display_control & 2U) != 0);
    }
    return modulation(texel, fragment.color, alpha);
}

void Renderer::draw(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, const Frame& frame, unsigned row_begin,
                    unsigned row_end) {
    const auto id = static_cast<std::uint8_t>((polygon.attributes >> 24U) & 63U);
    const auto shadow = ((polygon.attributes >> 4U) & 3U) == 3;
    const auto mask = shadow && id == 0;  // masque d'ombre : le pochoir seul
    const auto wireframe = polygon_alpha(polygon) == 0;
    const auto opaque = !translucent(polygon, (frame.display_control & 1U) != 0);
    const auto fog = (polygon.attributes & 0x8000U) != 0;
    const auto alpha = wireframe ? 31U : polygon_alpha(polygon);
    const auto equal_test = (polygon.attributes & 0x4000U) != 0;
    const auto translucent_depth = (polygon.attributes & 0x800U) != 0;
    const auto blending = (frame.display_control & 8U) != 0;
    // Test alpha : seuls les points d'alpha supérieur à ALPHA_TEST_REF, ou à 0.
    const auto reference = (frame.display_control & 4U) != 0 ? frame.registers.alpha_test() : 0U;
    // Pleine taille : fil de fer, opaque avec contours ou anticrénelage, translucide avec mélange.
    const auto full_size = wireframe || (opaque ? (frame.display_control & 0x30U) != 0 : blending);
    // Anticrénelage : couverture des points d'un opaque, et couche du dessous ;
    // pas pour une ombre, dont le pochoir ne suit que le test de profondeur.
    const auto anti_aliasing = (frame.display_control & 0x10U) != 0;
    const auto covering = opaque && anti_aliasing && !shadow;
    // Texture décodée une fois pour le polygone (DISP3DCNT bit 0, format non nul).
    const auto textured = (frame.display_control & 1U) != 0 && texture_format(polygon) != 0;
    const auto texture = textured ? texture_view(polygon.texture, polygon.palette) : TextureView{};
    // Texel du point précédent, gardé : il ne dépend que de s / 16 et t / 16,
    // souvent les mêmes pour deux points voisins (texture agrandie), et la
    // VRAM ne change pas pendant le rendu.
    Texel texel{};
    std::array<std::int32_t, 2> texel_at{};
    auto texel_known = false;
    rasterize(ram, polygon, (ram.swap_parameters & 2U) != 0, full_size, fragments_, static_cast<int>(row_begin), static_cast<int>(row_end),
              covering);
    for (const auto& fragment : fragments_) {
        if (wireframe && !fragment.edge) continue;
        const auto index = static_cast<std::size_t>(fragment.y) * width + static_cast<std::size_t>(fragment.x);
        auto& pixel = pixels_[index];
        if (shadow && !mask) {  // rendu d'ombre : le pochoir lu puis vidé, un autre identifiant
            const auto masked = stencil_[index] != 0;
            stencil_[index] = 0;
            if (masked || pixel.polygon_id == id) continue;
        }
        const auto front = depth_passes(fragment, pixel, equal_test);
        if (!front && !(covering && behind_edge(covered_[index], pixel, fragment.depth))) continue;
        if (mask) {
            stencil_[index] = 1;
            continue;
        }
        if (textured && (!texel_known || texel_at != std::array{fragment.s >> 4, fragment.t >> 4})) {
            texel = sample_texture(frame.vram, texture, fragment.s, fragment.t);
            texel_at = {fragment.s >> 4, fragment.t >> 4};
            texel_known = true;
        }
        const auto point = shade(polygon, fragment, alpha, frame, textured ? &texel : nullptr);
        if (point.alpha <= reference) continue;
        if (!front) {  // derrière le bord du dessus : la couche du dessous
            covered_[index].below = point.color;
            covered_[index].below_alpha = point.alpha;
            covered_[index].below_depth = fragment.depth;
            continue;
        }
        if (point.alpha == 31) translucent_ids_[index] = no_translucent_id;
        else if (!shadow) {  // un translucide ne repasse pas sur un point de son identifiant
            if (translucent_ids_[index] == id) continue;
            translucent_ids_[index] = id;
        }
        if (anti_aliasing) cover(covered_[index], pixel, fragment, covering, point.alpha);
        blend(pixel, point, blending);
        if (point.alpha == 31 || translucent_depth) pixel.depth = fragment.depth;
        pixel.fog = point.alpha == 31 ? fog : pixel.fog && fog;
        if (opaque) pixel.edge = fragment.edge;
        if (opaque || shadow) pixel.polygon_id = id;
    }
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
