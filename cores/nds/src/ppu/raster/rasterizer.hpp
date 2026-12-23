#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/render_pixel.hpp"

#include <array>
#include <cstdint>
#include <vector>

// Tracé d'un polygone convexe à l'écran (256 × 192 points), ligne par ligne.
// GBATEK ne donne pas la règle de remplissage ; choix de RavenCore :
// - y vers le bas : ligne = 192 - y de l'écran du moteur de géométrie ;
// - « petite taille » : un point est couvert si son centre est dans le
//   polygone, bords gauche et haut compris, droit et bas exclus ;
// - « pleine taille » (GBATEK, « Polygon Size » : les bords bas et droit
//   compris, sauf les bords droits verticaux) : sur chaque ligne, au centre
//   de la ligne, tous les points que touche l'intervalle entre les bords, le
//   point du bord droit exclu s'il commence juste sur ce bord ;
// - un polygone qui ne couvre le centre d'aucun point en couvre un, aux
//   attributs de son premier sommet (GBATEK : taille arrondie à 1 × 1 au
//   moins) ;
// - un segment ou un point (deux sommets de suite confondus : GBATEK les rend
//   toujours) est tracé comme une ligne entre ses sommets, et les bords d'un
//   fil de fer (alpha 0) comme des lignes, d'après une console
//   (edge_slope.hpp) ;
// - un polygone vu par la tranche (sommets alignés, tous distincts) n'est une
//   ligne qu'en pleine taille, et rien s'il est vertical : son bord droit est
//   alors exclu ;
// - profondeur en Z : (z / w + 1) × 800000h, interpolée à l'écran ; en W :
//   w, et couleur et texture, interpolés en perspective (par 1 / w) ;
// - pour l'anticrénelage, la couverture de chaque point par le polygone
//   (anti_aliasing.hpp).
namespace ravenemu::nds {

struct Fragment {
    int x{};
    int y{};
    std::uint32_t depth{};                // 24 bits
    std::array<std::uint8_t, 3> color{};  // 6 bits par composante
    std::int32_t s{};                     // texture, 4 bits de fraction
    std::int32_t t{};
    bool edge{};  // bord gauche ou droit de sa ligne, ou ligne du haut ou du bas
    std::uint8_t coverage{full_coverage};  // 0 à 31, seulement si demandée
};

// Les fragments du polygone, dans l'ordre des lignes puis des points.
// `w_buffer` : profondeur en W (SWAP_BUFFERS bit 1) ; `full_size` : pleine
// taille ; `with_coverage` : la couverture de chaque point.
std::vector<Fragment> rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer,
                                bool full_size = false, bool with_coverage = false);
// La même chose dans `fragments`, vidé d'abord : le rendu garde ainsi un seul
// tampon d'une image à l'autre. Seulement les lignes de [row_begin, row_end[ :
// celles-là mêmes que donne le polygone entier, pour un rendu par bandes.
void rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer, bool full_size,
               std::vector<Fragment>& fragments, int row_begin = 0, int row_end = 192, bool with_coverage = false);

} // namespace ravenemu::nds
