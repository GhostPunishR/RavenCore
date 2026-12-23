#include "ppu/raster/edge_slope.hpp"
#include "ppu/raster/rasterizer.hpp"
#include "render_scene.hpp"

#include "check.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <utility>
#include <vector>

// Segments et fils de fer : la règle des pentes d'edge_slope.hpp. Les valeurs
// attendues se calculent à la main d'après cette règle.
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t wire = 0xc0U;                   // alpha 0, les deux faces
constexpr std::uint32_t opaque = 0xc0U | (31U << 16U);
constexpr std::uint32_t blending = 8;
using Points = std::set<std::pair<int, int>>;

// Les lignes du bord, une par une depuis `top`, puis rien.
bool follows(const EdgeSlope& slope, int top, std::initializer_list<std::pair<int, int>> runs) {
    auto row = top;
    if (slope.top() != top || slope.at(top - 1).first <= slope.at(top - 1).last) return false;
    for (const auto& [first, last] : runs) {
        const auto run = slope.at(row++);
        if (run.first != first || run.last != last) return false;
    }
    return slope.bottom() == row - 1 && slope.at(row).first > slope.at(row).last;
}

void slope_test() {
    check(follows({0, 0, 5, 5}, 0, {{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 4}}), "diagonale : un point par ligne, sommet du bas exclu");
    check(follows({0, 0, 10, 5}, 0, {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {8, 9}}), "pente 2 : deux points par ligne, sans recouvrement");
    check(follows({0, 0, 7, 3}, 0, {{0, 1}, {2, 4}, {5, 6}}), "pente 7/3 : la position avancée d'un demi-point");
    // 1/10 tronqué à 18 bits : 2 × 5/10 reste sous 1.
    check(follows({0, 0, 5, 10}, 0, {{0, 0}, {0, 0}, {0, 0}, {1, 1}, {1, 1}, {2, 2}, {2, 2}, {3, 3}, {3, 3}, {4, 4}}),
          "pente 1/2 : l'inverse de la hauteur tronqué");
    check(follows({10, 0, 0, 5}, 0, {{8, 9}, {6, 7}, {4, 5}, {2, 3}, {0, 1}}), "vers la gauche : le miroir");
    check(follows({0, 5, 10, 0}, 0, {{8, 9}, {6, 7}, {4, 5}, {2, 3}, {0, 1}}), "sommets échangés : le même bord");
    check(follows({7, 2, 7, 5}, 2, {{7, 7}, {7, 7}, {7, 7}}), "vertical");
    check(follows({9, 4, 3, 4}, 4, {{3, 8}}), "horizontal : sommet de droite exclu");
    check(follows({9, 4, 9, 4}, 4, {{9, 9}}), "un point");
    // Les 9 bits bas de la position ne comptent pas pour la fin d'une ligne :
    // elle s'arrête ici un point trop tôt, comme sur la console.
    const EdgeSlope gap{0, 0, 169, 33};
    check(gap.at(27).last == 142 && gap.at(28).first == 143 && gap.at(28).last == 147 && gap.at(29).first == 149,
          "pente 169/33 : un trou avant la ligne 29");
}

Points drawn(RenderScene& scene, std::uint32_t control = 0) {
    scene.render(control);
    Points points;
    for (int y = 0; y < 192; ++y)
        for (int x = 0; x < 256; ++x)
            if (scene.at(static_cast<unsigned>(x), static_cast<unsigned>(y)).alpha != 0) points.emplace(x, y);
    return points;
}

// Coordonnées de l'écran 3D : ligne = 192 - y.
void segment_test() {
    const Points expected{{100, 92}, {101, 92}, {102, 93}, {103, 93}, {104, 93}, {105, 94}, {106, 94}};
    for (const auto attributes : {wire, opaque}) {
        RenderScene doubled_first;
        doubled_first.polygon({{100, 100}, {100, 100}, {107, 97}}, attributes);
        check(drawn(doubled_first) == expected, "segment : la pente de la console, le premier sommet doublé");
        RenderScene doubled_last;
        doubled_last.polygon({{107, 97}, {100, 100}, {100, 100}}, attributes);
        check(drawn(doubled_last) == expected, "segment : le même dans l'autre sens");
    }
    RenderScene outside;
    outside.polygon({{256, 100}, {256, 100}, {256, 50}}, opaque);
    outside.polygon({{10, 0}, {10, 0}, {50, 0}}, opaque);
    check(drawn(outside).empty(), "segments sur x = 256 et sous la dernière ligne : hors de l'écran, rien");
    // Couleur au centre du point : de 0 à 60 sur 10 points, 3, 9, 15… tronqués.
    RenderScene shaded;
    shaded.polygon({{100, 100}, {100, 100}, {110, 100}}, opaque, {0, 0, 0});
    shaded.ram.vertices.back().color = {60, 0, 0};
    shaded.render(0);
    const auto red = [&](unsigned x) { return shaded.at(x, 92).color[0]; };
    check(red(100) == 2 && red(105) == 32 && red(109) == 56, "segment : couleur interpolée au centre des points");
    RenderScene whole;
    whole.polygon({{3, 180}, {3, 180}, {200, 20}}, opaque);
    const auto all = rasterize(whole.ram, whole.ram.polygons.front(), false);
    std::vector<Fragment> part;
    Points bands;
    std::size_t count = 0;
    for (int row = 0; row < 192; row += 8) {
        rasterize(whole.ram, whole.ram.polygons.front(), false, false, part, row, row + 8);
        for (const auto& point : part) bands.emplace(point.x, point.y);
        count += part.size();
    }
    const auto same = std::all_of(all.begin(), all.end(), [&](const Fragment& point) { return bands.contains(std::pair{point.x, point.y}); });
    check(!all.empty() && same && count == all.size() && bands.size() == count, "segment par bandes de 8 lignes : les mêmes points, une fois");
}

void wireframe_test() {
    // (10, 20), (50, 24), (30, 40) : bords de pente 10, -5/4 et 1.
    const auto gentle = [](int x) { return 20 + (x - 10) / 10; };
    RenderScene scene;
    scene.polygon({{10, 172}, {50, 168}, {30, 152}}, wire);
    const auto points = drawn(scene, blending);
    auto continuous = true;
    for (int x = 10; x < 50; ++x) continuous = continuous && points.contains({x, gentle(x)});
    check(continuous, "fil de fer : le bord en pente douce d'un seul tenant");
    check(points.contains({20, 30}) && !points.contains({15, 21}) && !points.contains({30, 30}), "fil de fer : bord gauche, intérieur vide");
    RenderScene square;
    square.rectangle(10, 100, 20, 110, wire);
    const auto border = drawn(square, blending);
    check(border.size() == 36 && border.contains({19, 85}) && !border.contains({20, 85}), "carré : bord droit vertical au point d'avant");
}

// Sommets alignés, tous distincts : un polygone vu par la tranche.
void edge_on_test() {
    constexpr std::uint32_t edges = 0x20;  // marquage des contours : pleine taille
    const auto drawn_points = [](std::initializer_list<std::pair<int, int>> points, std::uint32_t control) {
        RenderScene scene;
        scene.polygon(points, opaque);
        return drawn(scene, control).size();
    };
    check(drawn_points({{100, 100}, {104, 98}, {108, 96}}, 0) == 0, "vu par la tranche, petite taille : rien");
    check(drawn_points({{100, 100}, {104, 98}, {108, 96}}, edges) == 8, "vu par la tranche, pleine taille : une ligne");
    check(drawn_points({{100, 100}, {100, 90}, {100, 80}}, edges) == 0, "vu par la tranche, vertical : bord droit exclu, rien");
    check(drawn_points({{100, 100}, {100, 100}, {100, 80}}, 0) == 20, "segment vertical : toujours dessiné");
}

void folded_quad_test() {
    // A, B, C, B : aire signée nulle, mais trois sommets non alignés.
    RenderScene scene;
    scene.polygon({{40, 140}, {100, 170}, {100, 120}, {100, 170}}, opaque);
    check(drawn(scene).contains({80, 50}), "quadrilatère replié : rempli, pas une ligne");
}

} // namespace

int main() {
    slope_test();
    segment_test();
    wireframe_test();
    edge_on_test();
    folded_quad_test();
    return 0;
}
