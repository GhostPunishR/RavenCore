#include "ppu/raster/rasterizer.hpp"
#include "render_scene.hpp"

#include "check.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

// Remplissage des polygones, d'après la règle de rasterizer.hpp : les points de
// chaque ligne se calculent à la main. Sommets en points, y vers le bas.
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

using Vertices = std::vector<std::pair<int, int>>;
using Rows = std::vector<std::pair<int, int>>;  // premier et dernier point
constexpr std::pair none{0, -1};

void place(RenderScene& scene, Vertices vertices) {
    for (auto& [x, y] : vertices) y = 192 - y;
    scene.polygon(vertices, opaque_attributes(0));
}

// Les lignes du polygone depuis `top`, chacune d'un seul tenant, et rien d'autre.
// `reversed` : le sens que donne le moteur de géométrie est l'inverse du vrai.
bool fills(const Vertices& vertices, bool full_size, int top, const Rows& expected, bool reversed = false) {
    RenderScene scene;
    place(scene, vertices);
    auto& turn = scene.ram.polygons.front().clockwise;
    turn = turn != reversed;
    std::map<int, std::vector<int>> rows;
    for (const auto& fragment : rasterize(scene.ram, scene.ram.polygons.front(), false, full_size)) rows[fragment.y].push_back(fragment.x);
    std::size_t filled = 0;
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto [first, last] = expected[index];
        if (last < first) continue;
        ++filled;
        const auto& row = rows[top + static_cast<int>(index)];
        if (row.size() != static_cast<std::size_t>(last - first + 1) || row.front() != first || row.back() != last) return false;
    }
    return std::erase_if(rows, [](const auto& row) { return row.second.empty(); }) == 0 && rows.size() == filled;
}

void convex_test() {
    // Bords deux fois plus larges que hauts : la moitié du haut les garde, celle
    // du bas les perd en petite taille.
    const Rows upper{{18, 21}, {16, 23}, {14, 25}, {12, 27}, {10, 29}};
    auto small = upper;
    small.insert(small.end(), {{12, 27}, {14, 25}, {16, 23}, {18, 21}, none});
    auto full = upper;
    full.insert(full.end(), upper.rbegin(), upper.rend());
    check(fills({{20, 10}, {10, 15}, {20, 20}, {30, 15}}, false, 10, small), "losange large, petite taille : bords du haut compris, du bas exclus");
    check(fills({{20, 10}, {10, 15}, {20, 20}, {30, 15}}, true, 10, full), "losange large, pleine taille : tous les bords compris");
    check(fills({{20, 10}, {30, 15}, {20, 20}, {10, 15}}, false, 10, small), "losange large, sommets dans l'autre sens : les mêmes points");

    // Bords deux fois plus hauts que larges : gauche compris, droit exclu, et au
    // moins un point par ligne.
    const Rows steep{{19, 19}, {19, 19}, {19, 19}, {18, 20}, {18, 20}, {17, 21}, {17, 21}, {16, 22}, {16, 22}, {15, 23},
                     {15, 23}, {15, 23}, {15, 23}, {16, 22}, {16, 22}, {17, 21}, {17, 21}, {18, 20}, {18, 20}, {19, 19}};
    check(fills({{20, 10}, {15, 20}, {20, 30}, {25, 20}}, false, 10, steep), "losange haut, petite taille : bord gauche compris, droit exclu");
    // Une pente de 1 se remplit comme un bord plus haut que large.
    check(fills({{20, 10}, {15, 15}, {20, 20}, {25, 15}}, false, 10,
                {{19, 19}, {18, 20}, {17, 21}, {16, 22}, {15, 23}, {15, 23}, {16, 22}, {17, 21}, {18, 20}, {19, 19}}),
          "losange à 45°, petite taille : bord gauche compris, droit exclu");
    // Bas plat : sa ligne garde aussi les bords en pente douce.
    check(fills({{10, 10}, {20, 15}, {40, 15}, {50, 10}}, false, 10, {{12, 47}, {14, 45}, {16, 43}, {18, 41}, {18, 41}}),
          "bas plat : bords en pente douce compris sur la dernière ligne");
}

void edge_on_test() {
    check(fills({{100, 92}, {104, 94}, {108, 96}}, false, 92, {}), "vu par la tranche, vers la droite, petite taille : rien");
    check(fills({{100, 92}, {104, 94}, {108, 96}}, true, 92, {{100, 101}, {102, 103}, {104, 105}, {106, 107}}),
          "vu par la tranche, pleine taille : une ligne");
    check(fills({{108, 92}, {104, 94}, {100, 96}}, false, 92, {{106, 106}, {104, 104}, {102, 102}, {100, 100}}),
          "vu par la tranche, vers la gauche, petite taille : un point par ligne");
    check(fills({{100, 92}, {100, 95}, {100, 97}}, false, 92, Rows(5, {100, 100})), "deux bords verticaux au même x : une colonne");
    check(fills({{100, 92}, {100, 95}, {100, 95}}, true, 92, Rows(3, {100, 100})), "segment vertical : une colonne");
    // Tous les sommets sur une ligne : le premier et ses deux voisins comptent.
    check(fills({{10, 50}, {30, 50}, {90, 50}, {20, 50}}, false, 50, {{10, 29}}), "polygone horizontal : le troisième sommet ne compte pas");
}

// Sommets qui remontent, et bords qui se croisent.
void crossing_test() {
    Rows expected(20, {10, 29});
    expected.insert(expected.end(), 10, {15, 29});
    check(fills({{10, 10}, {10, 30}, {15, 20}, {15, 40}, {30, 40}, {30, 10}}, false, 10, expected),
          "sommet qui remonte : la chaîne passe au bord suivant, sans revenir en arrière");
    // Le bord vertical x = 20 croise la diagonale à la ligne 20 : chacun prend
    // alors la place de l'autre, par son point intérieur.
    Rows crossed;
    for (int row = 0; row < 10; ++row) crossed.emplace_back(10 + row, 19);
    for (int row = 10; row < 20; ++row) crossed.emplace_back(19, 10 + row);
    check(fills({{10, 10}, {20, 10}, {20, 30}, {30, 30}}, false, 10, crossed), "bords croisés : remplis de l'un à l'autre");
    // Bord droit en pente douce, de 10 à 13 sur la ligne 10 : le bord gauche, au
    // point 12, n'est pas encore à sa droite.
    Rows started;
    for (int row = 0; row < 10; ++row) started.emplace_back(12, 13 + 4 * row);
    check(fills({{12, 10}, {12, 20}, {50, 20}, {10, 10}}, false, 10, started), "bord gauche dans les points du bord droit : pas encore croisés");
    // Trois premiers sommets presque alignés : le sens peut être l'inverse du
    // vrai. Chaque bord prend alors la place de l'autre.
    check(fills({{20, 10}, {10, 15}, {20, 20}, {30, 15}}, false, 10,
                {{19, 20}, {17, 22}, {15, 24}, {13, 26}, {11, 28}, {12, 27}, {14, 25}, {16, 23}, {18, 21}, none}, true),
          "losange large à l'envers : seuls les points intérieurs des bords du haut");
    check(fills({{20, 10}, {15, 15}, {20, 20}, {25, 15}}, false, 10,
                {{19, 19}, {18, 20}, {17, 21}, {16, 22}, {15, 23}, {15, 23}, {16, 22}, {17, 21}, {18, 20}, {19, 19}}, true),
          "losange à 45° à l'envers : les mêmes points");
    // A, B, C, B : replié sur lui-même, d'aire nulle, mais pas aligné.
    RenderScene folded;
    folded.polygon({{40, 140}, {100, 170}, {100, 120}, {100, 170}}, opaque_attributes(0));
    folded.render(0);
    check(folded.at(80, 50).alpha == 31, "quadrilatère replié : rempli, pas une ligne");
}

// Bord gauche de (50, 10) à (10, 12) : 20 points par ligne, le milieu de la
// ligne 10 en x = 40. Les points d'avant suivent le bord, colonne par colonne.
void shallow_edge_attributes_test() {
    RenderScene scene;
    place(scene, {{50, 10}, {10, 12}, {60, 12}, {60, 10}});
    scene.ram.vertices[0].color = {0, 0, 0};
    scene.ram.vertices[1].color = {40, 0, 0};
    scene.ram.vertices[0].clip[2] = 0;
    scene.ram.vertices[1].clip[2] = 40;  // z / w : 40 × 800h par point du bord
    const auto points = rasterize(scene.ram, scene.ram.polygons.front(), false);
    const auto at = [&](int x) {
        return *std::find_if(points.begin(), points.end(), [&](const Fragment& point) { return point.x == x && point.y == 10; });
    };
    check(points.front().x == 30 && at(30).color[0] == 19 && at(35).color[0] == 14 && at(39).color[0] == 10,
          "bord en pente douce : couleur du bord au centre de la colonne");
    RenderScene mirror;  // bord droit, de (10, 10) à (50, 12) : au milieu de la ligne 10 en x = 20
    place(mirror, {{0, 10}, {0, 12}, {50, 12}, {10, 10}});
    mirror.ram.vertices[2].color = {40, 0, 0};
    mirror.ram.vertices[3].color = {0, 0, 0};
    const auto right = rasterize(mirror.ram, mirror.ram.polygons.front(), false);
    const auto last = *std::find_if(right.rbegin(), right.rend(), [](const Fragment& point) { return point.y == 10; });
    check(last.x == 29 && last.color[0] == 19, "bord droit en pente douce : couleur du bord au centre de la colonne");
    check(at(30).depth == 0x80'0000U + 39'935 && at(39).depth == 0x80'0000U + 21'503, "bord en pente douce : profondeur du bord");
}

void bands_test() {
    for (const auto full_size : {false, true}) {
        RenderScene scene;
        scene.polygon({{3, 180}, {90, 12}, {250, 40}, {170, 188}}, opaque_attributes(0));
        const auto& polygon = scene.ram.polygons.front();
        const auto whole = rasterize(scene.ram, polygon, true, full_size, true);
        std::vector<Fragment> bands;
        for (int row = 0; row < 192; row += 8) {
            const auto part = rasterize(scene.ram, polygon, true, full_size, true, row, row + 8);
            bands.insert(bands.end(), part.begin(), part.end());
        }
        const auto same = [](const Fragment& a, const Fragment& b) {
            return a.x == b.x && a.y == b.y && a.depth == b.depth && a.color == b.color && a.edge == b.edge && a.coverage == b.coverage;
        };
        check(whole.size() > 10'000 && std::equal(whole.begin(), whole.end(), bands.begin(), bands.end(), same),
              "par bandes de 8 lignes : les mêmes points");
    }
}

} // namespace

int main() {
    convex_test();
    edge_on_test();
    crossing_test();
    shallow_edge_attributes_test();
    bands_test();
    return 0;
}
