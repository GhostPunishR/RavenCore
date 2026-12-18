#pragma once

#include "ppu/raster/anti_aliasing.hpp"
#include "ppu/raster/render_pixel.hpp"
#include "ppu/raster/render_registers.hpp"

// Marquage des contours (GBATEK, « EDGE_COLOR »), DISP3DCNT bit 5, une fois
// tous les polygones tracés : un point marqué comme bord d'un polygone opaque
// prend la couleur EDGE_COLOR[identifiant / 8] si l'un de ses quatre voisins
// (haut, bas, gauche, droite) a un autre identifiant et une profondeur plus
// grande que la sienne. Hors de l'écran, le voisin est le plan arrière :
// identifiant de CLEAR_COLOR, profondeur de CLEAR_DEPTH (choix de RavenCore,
// GBATEK ne parlant que de l'identifiant). Avec l'anticrénelage (`covered`
// non vide), un point de contour prend la couverture edge_marking_coverage.
namespace ravenemu::nds {

// Sur les lignes de [row_begin, row_end[, une fois tracées celles-ci et leurs
// voisines : les contours ne changent que la couleur, pas ce que lisent les
// voisins.
void mark_edges(RenderImage image, const RenderRegisters& registers, unsigned row_begin = 0, unsigned row_end = render_height,
                std::span<CoveredPixel> covered = {}) noexcept;

} // namespace ravenemu::nds
