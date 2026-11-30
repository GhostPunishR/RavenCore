#pragma once

#include "gpu/raster/render_pixel.hpp"
#include "gpu/raster/render_registers.hpp"

// Marquage des contours (GBATEK, « EDGE_COLOR »), DISP3DCNT bit 5, une fois
// tous les polygones tracés : un point marqué comme bord d'un polygone opaque
// prend la couleur EDGE_COLOR[identifiant / 8] si l'un de ses quatre voisins
// (haut, bas, gauche, droite) a un autre identifiant et une profondeur plus
// grande que la sienne. Hors de l'écran, le voisin est le plan arrière :
// identifiant de CLEAR_COLOR, profondeur de CLEAR_DEPTH (choix de RavenCore,
// GBATEK ne parlant que de l'identifiant).
namespace ravenemu::nds {

void mark_edges(RenderImage image, const RenderRegisters& registers) noexcept;

} // namespace ravenemu::nds
