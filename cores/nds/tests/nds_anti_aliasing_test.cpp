#include "ppu/raster/rasterizer.hpp"
#include "render_scene.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>
#include <map>

// Anticrénelage, d'après GBATEK (« DS 3D Toon, Edge, Fog, Alpha-Blending,
// Anti-Aliasing ») et les choix de RavenCore (anti_aliasing.hpp). Le plan
// arrière est noir et transparent (alpha 0) ; les polygones sont blancs.
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t anti_aliasing = 0x10;
constexpr std::uint32_t edges = 0x20;
const Color white{63, 63, 63};
const Color red{63, 0, 0};
const Color blue{0, 0, 63};

// Bord gauche à 45° : de x = 0 (ligne 0) à x = 10 (ligne 10) ; au centre de
// la ligne r, il passe par le centre du point r.
void diagonal(RenderScene& scene, std::uint32_t attributes, Color color = white, std::int32_t z = 0) {
    scene.polygon({{0, 192}, {40, 192}, {40, 182}, {10, 182}}, attributes, color, z);
}

// Couverture des points d'une ligne, par x.
std::map<int, unsigned> coverage(const RenderScene& scene, int row, bool with_coverage = true) {
    std::map<int, unsigned> result;
    for (const auto& fragment : rasterize(scene.ram, scene.ram.polygons.front(), false, true, with_coverage))
        if (fragment.y == row) result[fragment.x] = fragment.coverage;
    return result;
}

// Couvertures des points d'un bord, puis pleine de `first` à `last`.
std::map<int, unsigned> run(std::map<int, unsigned> edge, int first, int last) {
    for (int x = first; x <= last; ++x) edge[x] = full_coverage;
    return edge;
}

void coverage_test() {
    RenderScene slanted;
    diagonal(slanted, opaque_attributes(0));
    const auto row = coverage(slanted, 3);
    check(row.at(3) == 16 && row.at(4) == 31 && row.at(39) == 31, "bord à 45° par le centre du point : moitié (16), puis plein");
    check(coverage(slanted, 3, false).at(3) == full_coverage, "sans anticrénelage : couverture pleine");
    // Bord gauche de x = 0 (ligne 0) à x = 5 (ligne 10) : au milieu de la ligne
    // 1, en x = 0,75, dans le point 0, que trace aussi le triangle voisin.
    RenderScene quarter;
    quarter.polygon({{0, 192}, {20, 192}, {20, 182}, {5, 182}}, opaque_attributes(0));
    RenderScene neighbour;
    neighbour.polygon({{0, 192}, {5, 182}, {0, 182}}, opaque_attributes(0));
    const auto inside = coverage(quarter, 1);
    const auto outside = coverage(neighbour, 1);
    check(inside.at(0) == 8 && inside.at(1) == 31 && outside.at(0) == 24, "bord plus haut que large : les deux voisins se partagent son point (8 + 24)");
    // Bord en pente de 4 points par ligne : au centre de ses quatre points de la
    // ligne 2, il passe à 1/8, 3/8, 5/8 et 7/8 de la hauteur du point.
    RenderScene shallow;
    shallow.polygon({{0, 192}, {60, 192}, {60, 182}, {40, 182}}, opaque_attributes(0));
    RenderScene below;
    below.polygon({{0, 192}, {40, 182}, {0, 182}}, opaque_attributes(0));
    check(coverage(shallow, 2) == run({{8, 4}, {9, 12}, {10, 20}, {11, 28}}, 12, 59), "bord en pente douce : la couverture monte le long de ses points");
    check(coverage(below, 2) == run({{8, 28}, {9, 20}, {10, 12}, {11, 4}}, 0, 7), "son voisin : le reste de chaque point");
    // Bords croisés sous la ligne 9 : le bord vertical x = 20 passe à gauche, et
    // le point d'avant, hors du polygone, n'a aucune couverture.
    RenderScene crossed;
    crossed.polygon({{10, 192}, {20, 192}, {20, 172}, {30, 172}}, opaque_attributes(0));
    const auto after = coverage(crossed, 15);
    check(after.at(19) == 0 && after.at(20) == 31 && after.at(25) == 16, "bords croisés : couverture nulle avant le bord vertical");
    RenderScene square;  // bords verticaux et horizontaux sur les limites des points
    square.rectangle(10, 172, 20, 182, opaque_attributes(0));
    const auto straight = coverage(square, 15);
    check(straight.at(10) == 31 && straight.at(19) == 31, "bords droits : couverture pleine");
    RenderScene dot;  // trois sommets au même point
    dot.polygon({{50, 100}, {50, 100}, {50, 100}}, opaque_attributes(0));
    check(rasterize(dot.ram, dot.ram.polygons.front(), false, true, true).front().coverage == 0, "polygone d'un point : couverture nulle");
    RenderScene segment;  // aire nulle : les points du segment restent
    segment.polygon({{50, 100}, {60, 100}, {60, 100}}, opaque_attributes(0));
    check(rasterize(segment.ram, segment.ram.polygons.front(), false, true, true).front().coverage == full_coverage, "segment : couverture pleine");
}

void blending_test() {
    RenderScene clear;  // sur le plan arrière transparent : le bord devient translucide
    diagonal(clear, opaque_attributes(0));
    clear.render(anti_aliasing);
    check(clear.at(3, 3).color == white && clear.at(3, 3).alpha == 16 && clear.at(4, 3).alpha == 31,
          "sur un plan arrière d'alpha 0 : couleur gardée, alpha × couverture / 31");
    clear.render(0);
    check(clear.at(3, 3).alpha == 31, "DISP3DCNT bit 4 à 0 : pas d'anticrénelage");

    RenderScene front;  // un rouge derrière, tracé avant : le bord s'y mêle
    front.rectangle(0, 150, 60, 192, opaque_attributes(1), red, 2048);
    diagonal(front, opaque_attributes(0));
    front.render(anti_aliasing);
    check(front.at(3, 3).color == Color{63, 32, 32} && front.at(3, 3).alpha == 31, "bord mêlé au point opaque du dessous : (dessus × 16 + dessous × 15) / 31");
    RenderScene after;  // le même rouge, tracé après, derrière le bord : il devient la couche du dessous
    diagonal(after, opaque_attributes(0));
    after.rectangle(0, 150, 60, 192, opaque_attributes(1), red, 2048);
    after.render(anti_aliasing);
    check(after.at(3, 3).color == Color{63, 32, 32} && after.at(2, 3).color == red, "deux couches : un polygone tracé après, derrière le bord, passe dessous");

    RenderScene translucent;  // ni les translucides
    diagonal(translucent, 0xc0U | (20U << 16U));
    translucent.render(anti_aliasing | 8);
    check(translucent.at(3, 3).alpha == 20, "polygone translucide : pas d'anticrénelage");
    RenderScene dot;  // GBATEK : les polygones d'un point disparaissent
    dot.polygon({{50, 100}, {50, 100}, {50, 100}}, opaque_attributes(0));
    dot.render(0);
    const auto shown = dot.at(50, 92).alpha;
    dot.render(anti_aliasing);
    check(shown == 31 && dot.at(50, 92).alpha == 0, "polygone d'un point : invisible avec l'anticrénelage");
}

void seam_test() {
    // Un carré en deux triangles de même profondeur : la diagonale ne laisse pas voir le plan arrière.
    RenderScene mesh;
    mesh.polygon({{10, 150}, {50, 150}, {50, 190}}, opaque_attributes(0), red);
    mesh.polygon({{10, 150}, {50, 190}, {10, 190}}, opaque_attributes(0), blue);
    mesh.render(anti_aliasing);
    auto solid = true;
    auto mixed = false;
    for (unsigned row = 3; row < 41; ++row)
        for (unsigned x = 11; x < 49; ++x) {
            const auto& pixel = mesh.at(x, row);
            solid = solid && pixel.alpha == 31;
            mixed = mixed || (pixel.color[0] != 0 && pixel.color[2] != 0);
        }
    check(solid && mixed, "deux polygones voisins : opaques le long du bord commun, leurs couleurs mêlées");
}

void edge_marking_test() {
    RenderScene scene;
    scene.registers.write(0x330 - 0x320, 0x001f'0000U, 0xffff'0000U);  // EDGE_COLOR 1 : rouge
    scene.rectangle(10, 10, 20, 20, opaque_attributes(8));               // lignes 172 à 181, colonnes 10 à 19
    scene.render(edges | anti_aliasing);
    check(scene.at(10, 176).color == red && scene.at(10, 176).alpha == edge_marking_coverage && scene.at(15, 176).alpha == 31,
          "point de contour : couverture 16 au lieu de la sienne");
    RenderScene over;  // sur un polygone opaque bleu, derrière : couleur du contour mêlée
    over.registers.write(0x330 - 0x320, 0x001f'0000U, 0xffff'0000U);
    over.rectangle(0, 0, 40, 40, opaque_attributes(16), blue, 2048);
    over.rectangle(10, 10, 20, 20, opaque_attributes(8), white);
    over.render(edges | anti_aliasing);
    check(over.at(10, 176).color == Color{32, 0, 30} && over.at(10, 176).alpha == 31, "contour mêlé au point du dessous");
}

void shadow_test() {
    // Une ombre d'alpha 31 compte comme opaque, mais ne prend pas de couche du
    // dessous : son masque, derrière le bord, ne marque pas le pochoir.
    RenderScene scene;
    diagonal(scene, opaque_attributes(1));
    scene.rectangle(0, 182, 40, 192, opaque_attributes(0) | 0x30U, white, 2048);  // masque, derrière
    scene.rectangle(0, 182, 40, 192, opaque_attributes(2) | 0x30U, red, -2048);   // ombre, devant
    scene.render(0);
    const auto plain = scene.at(3, 3).color;
    scene.render(anti_aliasing);
    check(plain == red && scene.at(3, 3).color == red && scene.at(3, 3).alpha == 31, "ombre d'alpha 31 : la même avec ou sans anticrénelage");
}

void band_test() {
    RenderScene scene;  // rendu par bandes de 8 lignes : les mêmes points
    scene.registers.write(0x330 - 0x320, 0x001f'0000U, 0xffff'0000U);
    scene.rectangle(0, 100, 60, 192, opaque_attributes(16), blue, 2048);
    diagonal(scene, opaque_attributes(8));
    scene.polygon({{30, 120}, {70, 130}, {50, 170}}, opaque_attributes(0), red);
    scene.render(edges | anti_aliasing);
    Renderer bands;
    bands.begin(scene.ram, edges | anti_aliasing, scene.registers, scene.vram);
    for (unsigned end = 8; end <= Renderer::height; end += 8) bands.advance(end);
    const auto same = [&](const Renderer& other) {
        for (unsigned row = 0; row < Renderer::height; ++row)
            for (unsigned x = 0; x < Renderer::width; ++x) {
                const auto& a = scene.at(x, row);
                const auto& b = other.pixel(x, row);
                if (a.color != b.color || a.alpha != b.alpha) return false;
            }
        return true;
    };
    check(same(bands), "par bandes : les mêmes points qu'un rendu d'un bloc");
    // Tracées de bas en haut par deux Tracer, puis finies dans l'ordre ; deux
    // fois, car les Tracer resservent d'une image à l'autre.
    Renderer shared;
    std::array<Renderer::Tracer, 2> tracers;
    for (unsigned image = 0; image < 2; ++image) {
        shared.begin(scene.ram, edges | anti_aliasing, scene.registers, scene.vram);
        for (unsigned band = Renderer::height / 8; band-- > 0;) shared.trace(tracers[band % 2], band * 8, band * 8 + 8);
        for (unsigned end = 8; end < Renderer::height; end += 8) check(shared.finish(end) == end - 1, "la dernière ligne tracée attend la suivante");
        check(shared.finish(Renderer::height) == Renderer::height && same(shared), "bandes tracées dans le désordre : les mêmes points");
    }
}

} // namespace

int main() {
    coverage_test();
    blending_test();
    seam_test();
    edge_marking_test();
    shadow_test();
    band_test();
    return 0;
}
