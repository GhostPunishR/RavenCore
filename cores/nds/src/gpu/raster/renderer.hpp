#pragma once

#include "gpu/geometry/polygon_ram.hpp"
#include "gpu/raster/render_registers.hpp"

#include <array>
#include <cstdint>
#include <span>

// Rendu 3D (GBATEK, « DS 3D Overview », « DS 3D Rear-Plane », « DS 3D Polygon
// Attributes », « DS 3D Toon, Edge, Fog, Alpha-Blending, Anti-Aliasing », «
// DS 3D Final 2D Output ») : une image de 256 × 192 points, refaite à la
// ligne 214 de chaque image depuis la RAM de rendu, et lue en BG0 par le
// moteur A.
// - plan arrière : CLEAR_COLOR (couleur, alpha, identifiant) et CLEAR_DEPTH
//   (15 bits étendus à 24 : X × 200h + ((X + 1) / 8000h) × 1FFh) ;
// - polygones opaques (alpha 31) et en fil de fer (alpha 0 : seuls les bords,
//   à l'alpha 31), puis translucides (1 à 30), dans l'ordre de la RAM ;
// - test de profondeur : plus proche, ou égal à ±200h près (POLYGON_ATTR bit
//   14) ; un translucide n'écrit sa profondeur qu'avec le bit 11 ;
// - test alpha (DISP3DCNT bit 2, ALPHA_TEST_REF) ;
// - mélange des translucides (DISP3DCNT bit 3) : (P × (A + 1) + F × (31 - A))
//   / 32, alpha max(P, F) ; sans mélange si le point du dessous a l'alpha 0.
// Couleurs : celles des sommets, interpolées (rasterizer.hpp).
// Pas encore : textures, plan arrière en bitmap, tri automatique des
// translucides, polygones d'ombre, contours, brouillard, anticrénelage,
// ombrage toon.
namespace ravenemu::nds {

class Renderer {
public:
    static constexpr unsigned width = 256;
    static constexpr unsigned height = 192;
    static constexpr std::uint16_t transparent = 0x8000;  // point vide pour la composition 2D

    struct Pixel {
        std::array<std::uint8_t, 3> color{};  // 6 bits
        std::uint8_t alpha{};                 // 5 bits
        std::uint32_t depth{};                // 24 bits
        std::uint8_t polygon_id{};
    };

    void render(const geometry::PolygonRam& ram, std::uint32_t display_control, const RenderRegisters& registers);
    // Ligne en BGR555 ; `transparent` là où l'alpha est nul.
    void line(unsigned row, std::span<std::uint16_t, width> out) const noexcept;
    [[nodiscard]] const Pixel& pixel(unsigned x, unsigned y) const noexcept { return pixels_[y * width + x]; }

private:
    void clear(const RenderRegisters& registers) noexcept;
    void draw(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, std::uint32_t display_control,
              const RenderRegisters& registers);

    std::array<Pixel, width * height> pixels_{};
};

// CLEAR_DEPTH, 15 bits vers 24 (GBATEK).
constexpr std::uint32_t expand_depth(std::uint32_t value) noexcept { return value * 0x200U + ((value + 1U) / 0x8000U) * 0x1ffU; }

} // namespace ravenemu::nds
