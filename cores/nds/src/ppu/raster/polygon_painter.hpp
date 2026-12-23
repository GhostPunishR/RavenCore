#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/anti_aliasing.hpp"
#include "ppu/raster/render_pixel.hpp"
#include "ppu/raster/render_registers.hpp"
#include "ppu/raster/span_points.hpp"
#include "ppu/raster/texture_blend.hpp"
#include "ppu/raster/texture_row.hpp"
#include "ppu/vram.hpp"

#include <array>
#include <cstdint>
#include <span>

// Pose les points d'un polygone sur l'image, une ligne à la fois : test de
// profondeur, puis texture et couleur des seuls points visibles, puis
// mélange. Les règles et les choix sont décrits dans renderer.hpp.
namespace ravenemu::nds {

// Ce que le rendu d'une image lit, hors de la RAM des polygones.
struct RenderFrame {
    const Vram& vram;
    const RenderRegisters& registers;
    std::uint32_t display_control;  // DISP3DCNT
};

// Ce que le tracé des polygones écrit.
struct RenderTarget {
    static constexpr std::uint8_t no_translucent_id = 0xff;

    RenderImage pixels;
    std::span<std::uint8_t> stencil;          // pochoir des ombres
    std::span<std::uint8_t> translucent_ids;  // du dernier point translucide, ou no_translucent_id
    std::span<CoveredPixel> covered;          // anticrénelage ; vide sans lui
};

// Tracé avec les translucides : alpha de 1 à 30, ou texture A3I5 ou A5I3.
[[nodiscard]] bool translucent(const geometry::Polygon& polygon, bool textures) noexcept;

class PolygonPainter {
public:
    // `texels` sert de tampon d'un polygone à l'autre.
    PolygonPainter(const RenderFrame& frame, const geometry::Polygon& polygon, const RenderTarget& target, TextureRow& texels) noexcept;

    // Pleine taille (GBATEK, « Polygon Size »), et couverture des points.
    [[nodiscard]] bool full_size() const noexcept { return full_size_; }
    [[nodiscard]] bool covering() const noexcept { return covering_; }

    void paint(SpanPoints& points) noexcept;

private:
    template <typename T>
    using Row = SpanPoints::Row<T>;

    // Sort de chaque point au test de profondeur ; `behind` : derrière un bord
    // de l'image anticrénelée, il va dans la couche du dessous.
    static constexpr std::uint8_t hidden = 0;
    static constexpr std::uint8_t front = 1;
    static constexpr std::uint8_t behind = 2;

    void test_depth(const SpanPoints& points, std::size_t at) noexcept;
    void test_special(const SpanPoints& points, std::size_t at) noexcept;
    [[nodiscard]] bool passes(std::uint32_t depth, const RenderPixel& pixel) const noexcept;
    void shade(const SpanPoints& points, unsigned begin, unsigned end) noexcept;
    void modulate(const SpanPoints& points, unsigned begin, unsigned end) noexcept;
    void put_opaque(const SpanPoints& points, std::size_t at, unsigned begin, unsigned end) noexcept;
    void put(const SpanPoints& points, std::size_t at, unsigned begin, unsigned end) noexcept;

    const RenderFrame& frame_;
    const RenderTarget& target_;
    TextureRow& texels_;
    std::uint8_t id_;
    std::uint8_t mode_;
    std::uint8_t alpha_;
    std::uint8_t alpha_reference_;  // test alpha : seuls les points d'alpha supérieur
    bool shadow_;
    bool mask_;  // masque d'ombre : le pochoir seul
    bool wireframe_;
    bool opaque_;
    bool fog_;
    bool equal_test_;
    bool translucent_depth_;
    bool blending_;
    bool anti_aliasing_;
    bool full_size_;
    bool covering_;
    bool textured_;
    Row<std::uint8_t> seen_;
    std::array<Row<std::uint8_t>, 3> color_;
    Row<std::uint8_t> opacity_;
};

} // namespace ravenemu::nds
