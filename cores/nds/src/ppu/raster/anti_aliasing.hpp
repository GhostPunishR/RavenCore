#pragma once

#include "ppu/raster/render_pixel.hpp"

#include <array>
#include <cstdint>
#include <span>

// Anticrénelage (GBATEK, « DS 3D Toon, Edge, Fog, Alpha-Blending,
// Anti-Aliasing »), DISP3DCNT bit 4, une fois tous les polygones tracés : les
// points du bord d'un polygone opaque peuvent devenir translucides, jamais
// ceux de son intérieur ni ceux d'un translucide. Par accident, les fils de
// fer aussi, et les polygones d'un point disparaissent ; les points de
// contour (EDGE_COLOR) ne suivent pas leur couverture, mais deviennent
// translucides (« alpha=16 or so? »).
// GBATEK ne donne ni la couverture d'un bord, ni avec quoi il se mêle ; choix
// de RavenCore :
// - couverture d'un point par son polygone (0 à 31, rasterizer.hpp),
//   partielle seulement aux points des bords, que trace aussi le polygone voisin
//   de l'autre côté : par bord, 32 × (1/2 + d), 31 au plus, d étant la distance
//   de son centre au bord, vers l'intérieur, à la verticale pour un bord en
//   pente douce, à l'horizontale pour un autre ; les deux voisins se partagent
//   ainsi le point. Une console confirme les points de couverture nulle, donc
//   invisibles (docs/nds_test_roms.md). Par les bords gauche et droit de sa
//   ligne, la somme des deux moins 31 ; 0 pour un polygone d'un point ; les
//   segments gardent tous leurs points ;
// - deux couches : chaque point garde, sous le point opaque du dessus, le
//   plus proche des autres (polygone opaque ou plan arrière), même tracé
//   après lui, pour qu'un bord se mêle à ce qui est vraiment derrière lui et
//   que deux polygones voisins ne laissent pas voir le plan arrière entre eux ;
// - mélange, à la couverture c : couleur et alpha = (dessus × c + dessous ×
//   (31 - c)) / 31 ; sur un dessous d'alpha 0 (plan arrière transparent), la
//   couleur reste et l'alpha devient alpha × c / 31 ;
// - un point translucide n'y change rien, sauf un point d'alpha 31, qui
//   recouvre le bord : couverture pleine ; une ombre d'alpha 31 compte comme
//   ce point-là, son pochoir ne suivant que le test de profondeur ;
// - après les contours, avant le brouillard.
namespace ravenemu::nds {

// Ce que l'anticrénelage garde d'un point pendant le rendu : hors état
// instantané, comme le pochoir (l'état attend la fin du rendu).
struct CoveredPixel {
    std::uint8_t coverage{full_coverage};  // du point opaque du dessus
    std::array<std::uint8_t, 3> below{};   // le plus proche des autres points opaques
    std::uint8_t below_alpha{};
    std::uint32_t below_depth{0xff'ffff};
};

using CoveredImage = std::span<CoveredPixel, render_width * render_height>;

// Couverture d'un point de contour.
inline constexpr std::uint8_t edge_marking_coverage = 16;

// Sur les lignes de [row_begin, row_end[ ; chaque point ne dépend que de lui.
void anti_alias(RenderImage image, std::span<const CoveredPixel, render_width * render_height> covered, unsigned row_begin = 0,
                unsigned row_end = render_height) noexcept;

} // namespace ravenemu::nds
