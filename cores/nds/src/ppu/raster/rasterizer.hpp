#pragma once

#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/render_pixel.hpp"

#include <array>
#include <cstdint>
#include <vector>

// Tracé d'un polygone à l'écran (256 × 192 points), ligne par ligne. GBATEK ne
// donne que l'idée de la règle de remplissage (« Polygon Size ») : selon les cas,
// un polygone perd ses bords bas et droit (« petite taille ») ou les garde
// (« pleine taille »), sauf un bord droit vertical. RavenCore déduit le détail de
// captures d'une console (docs/nds_test_roms.md) :
// - y vers le bas : ligne = 192 - y de l'écran du moteur de géométrie ;
// - du sommet du haut partent deux chaînes de bords, la gauche et la droite,
//   d'après le sens des sommets (polygon_assembler.hpp) ; une chaîne passe au
//   sommet suivant tant qu'il n'est pas plus bas que la ligne ;
// - chaque bord a ses points sur la ligne (edge_slope.hpp) ; un bord droit
//   vertical prend ceux d'avant, sauf si le gauche est vertical au même x ;
// - pleine taille : du premier point du bord gauche au dernier du bord droit ;
// - petite taille : un bord en pente douce (plus large que haut) est compris s'il
//   est au-dessus du polygone, exclu s'il est dessous, sauf sur la dernière ligne
//   d'un bas plat ; un autre est compris à gauche, exclu à droite. Une ligne au
//   bord gauche compris garde au moins un point ;
// - bords croisés (le gauche à droite de l'autre) : du dernier point du bord
//   droit au premier du bord gauche ;
// - deux bords entre les deux mêmes points (segment, polygone d'un point) : tous
//   les points du bord, quelle que soit la taille ;
// - polygone horizontal : du plus à gauche au plus à droite du premier sommet et
//   de ses deux voisins, le dernier point exclu ;
// - profondeur en Z : (z / w + 1) × 800000h, interpolée à l'écran ; en W :
//   w, et couleur et texture, interpolés en perspective (par 1 / w), d'un bord
//   à l'autre au milieu de la ligne ; les points d'un bord en pente douce au-delà
//   de ce milieu ont les valeurs du bord (choix de RavenCore) ;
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

// Les fragments du polygone, dans l'ordre des lignes puis des points, dans les
// lignes [row_begin, row_end[. `w_buffer` : profondeur en W (SWAP_BUFFERS bit
// 1) ; `full_size` : pleine taille ; `with_coverage` : la couverture de chaque
// point. Pour les tests : le rendu lit les lignes sans passer par ces
// fragments (polygon_rows.hpp).
std::vector<Fragment> rasterize(const geometry::PolygonRam& ram, const geometry::Polygon& polygon, bool w_buffer,
                                bool full_size = false, bool with_coverage = false, int row_begin = 0, int row_end = 192);

} // namespace ravenemu::nds
