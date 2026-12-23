#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/exact_division.hpp"
#include "ppu/raster/rasterizer.hpp"
#include "ppu/raster/renderer.hpp"

#include "check.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <utility>

// Rendu 3D, d'après GBATEK (« DS 3D Rear-Plane », « DS 3D Polygon
// Attributes », « DS 3D Toon, Edge, Fog, Alpha-Blending, Anti-Aliasing ») et
// les choix de RavenCore pour le remplissage (rasterizer.hpp). Polygones
// posés à la main dans la RAM de rendu ; écran du moteur de géométrie,
// (0, 0) en bas à gauche.
namespace {

using namespace ravenemu::nds;
using geometry::PolygonRam;
using ravenemu::testing::check;

constexpr std::uint32_t opaque = 0xc0U | (31U << 16U);
constexpr std::int32_t one = 4096;

struct Scene {
    PolygonRam ram;
    RenderRegisters registers;
    Renderer renderer;
    Vram vram;

    Scene() { registers.write(0x354 - 0x320, 0x7fff, 0xffffU); }  // CLEAR_DEPTH : le plus loin, comme les jeux

    std::uint16_t vertex(int x, int y, std::array<std::uint8_t, 3> color = {63, 63, 63}, std::int32_t z = 0, std::int32_t w = one) {
        geometry::Vertex vertex;
        vertex.screen_x = x;
        vertex.screen_y = y;
        vertex.clip = {0, 0, z, w};
        vertex.color = color;
        ram.vertices.push_back(vertex);
        return static_cast<std::uint16_t>(ram.vertices.size() - 1);
    }
    void polygon(std::initializer_list<std::uint16_t> vertices, std::uint32_t attributes = opaque) {
        geometry::Polygon polygon;
        polygon.attributes = attributes;
        for (const auto index : vertices) polygon.vertices[polygon.count++] = index;
        ram.polygons.push_back(polygon);
    }
    // Rectangle de (x0, y0) à (x1, y1), coordonnées de l'écran 3D.
    void rectangle(int x0, int y0, int x1, int y1, std::array<std::uint8_t, 3> color, std::uint32_t attributes = opaque, std::int32_t z = 0,
                   std::int32_t w = one) {
        polygon({vertex(x0, y0, color, z, w), vertex(x1, y0, color, z, w), vertex(x1, y1, color, z, w), vertex(x0, y1, color, z, w)}, attributes);
    }
    void render(std::uint32_t display_control = 0) { renderer.render(ram, display_control, registers, vram); }
    // Point (x, ligne depuis le haut).
    [[nodiscard]] const Renderer::Pixel& at(unsigned x, unsigned row) const { return renderer.pixel(x, row); }
};

void clear_test() {
    Scene scene;
    scene.registers.write(0x350 - 0x320, 31U | (16U << 16U) | (5U << 24U), 0xffff'ffffU);
    scene.registers.write(0x354 - 0x320, 0xc000, 0xffff'ffffU);  // bit 15 inutilisé
    scene.render();
    check(scene.at(0, 0).color == std::array<std::uint8_t, 3>{63, 0, 0} && scene.at(255, 191).alpha == 16 &&
              scene.at(7, 9).polygon_id == 5 && scene.at(7, 9).depth == 0x80'0000U,
          "plan arrière : CLEAR_COLOR (couleur, alpha, identifiant), CLEAR_DEPTH");
    check(expand_depth(0x7fff) == 0xff'ffffU && expand_depth(0) == 0 && expand_depth(1) == 0x200, "profondeur de 15 bits étendue à 24");
}

void coverage_test() {
    Scene scene;
    scene.rectangle(10, 100, 20, 110, {63, 0, 0});
    scene.render();
    unsigned covered = 0;
    for (unsigned row = 0; row < 192; ++row)
        for (unsigned x = 0; x < 256; ++x) covered += scene.at(x, row).alpha != 0 ? 1U : 0U;
    check(covered == 100 && scene.at(10, 82).alpha == 31 && scene.at(19, 91).alpha == 31 && scene.at(20, 82).alpha == 0 &&
              scene.at(10, 92).alpha == 0,
          "rectangle de 10 × 10 : bords gauche et haut compris, droit et bas exclus");

    // Deux triangles qui partagent une diagonale : chaque point une fois.
    Scene pair;
    const auto a = pair.vertex(30, 30);
    const auto b = pair.vertex(77, 41);
    const auto c = pair.vertex(52, 90);
    const auto d = pair.vertex(21, 70);
    pair.polygon({a, b, c});
    pair.polygon({a, c, d});
    std::set<std::pair<int, int>> seen;
    std::size_t total = 0;
    for (const auto& polygon : pair.ram.polygons)
        for (const auto& fragment : rasterize(pair.ram, polygon, false)) {
            seen.insert({fragment.x, fragment.y});
            ++total;
        }
    check(total == seen.size() && total > 1000, "arête partagée : aucun point compté deux fois");
    // Ni trou : les deux triangles couvrent exactement le quadrilatère.
    Scene whole;
    whole.polygon({whole.vertex(30, 30), whole.vertex(77, 41), whole.vertex(52, 90), whole.vertex(21, 70)});
    std::set<std::pair<int, int>> quad;
    for (const auto& fragment : rasterize(whole.ram, whole.ram.polygons.front(), false)) quad.insert({fragment.x, fragment.y});
    check(seen == quad, "arête partagée : ni trou, les deux triangles couvrent le quadrilatère");
}

void depth_test() {
    Scene scene;
    scene.rectangle(0, 0, 50, 50, {63, 0, 0}, opaque, one / 2);   // plus loin
    scene.rectangle(25, 25, 75, 75, {0, 63, 0}, opaque, -one / 2);  // plus proche, dessiné après
    scene.rectangle(10, 10, 60, 60, {0, 0, 63}, opaque, 0);        // entre les deux
    scene.render();
    check(scene.at(30, 150).color == std::array<std::uint8_t, 3>{0, 63, 0} && scene.at(15, 160).color == std::array<std::uint8_t, 3>{0, 0, 63},
          "le plus proche gagne, quel que soit l'ordre");
    // w = 4,0 : un pas de z (1/4096) décale la profondeur de 200h.
    Scene equal;
    equal.rectangle(0, 0, 50, 50, {63, 0, 0}, opaque, 0, 4 * one);
    equal.rectangle(0, 0, 50, 50, {0, 63, 0}, opaque, 0, 4 * one);              // même profondeur : « plus proche » échoue
    equal.rectangle(0, 0, 50, 50, {0, 0, 63}, opaque | 0x4000U, 1, 4 * one);    // plus loin de 200h : « égal » passe
    equal.rectangle(60, 0, 110, 50, {63, 0, 0}, opaque, 0, 4 * one);
    equal.rectangle(60, 0, 110, 50, {0, 0, 63}, opaque | 0x4000U, 2, 4 * one);  // 400h : échoue
    equal.render();
    check(equal.at(10, 180).color == std::array<std::uint8_t, 3>{0, 0, 63} && equal.at(70, 180).color == std::array<std::uint8_t, 3>{63, 0, 0},
          "test d'égalité (bit 14), à 200h près");
    Scene same;
    same.rectangle(0, 0, 10, 10, {63, 0, 0});
    same.rectangle(0, 0, 10, 10, {0, 63, 0});
    same.render();
    check(same.at(5, 185).color == std::array<std::uint8_t, 3>{63, 0, 0}, "test « plus proche » strict : à profondeur égale, le premier reste");
}

void translucency_test() {
    Scene scene;
    scene.rectangle(0, 0, 40, 40, {0, 0, 63}, 0xc0U | (15U << 16U), -one / 2);  // translucide, devant, en premier
    scene.rectangle(0, 0, 40, 40, {63, 0, 0});                                 // opaque, derrière
    scene.render(8);                                                          // mélange
    check(scene.at(5, 180).color == std::array<std::uint8_t, 3>{31, 0, 31} && scene.at(5, 180).alpha == 31,
          "translucide après l'opaque : (P × 16 + F × 16) / 32, alpha max");
    scene.render(0);
    check(scene.at(5, 180).color == std::array<std::uint8_t, 3>{0, 0, 63} && scene.at(5, 180).alpha == 15, "sans mélange : remplacé");
    Scene over_clear;
    over_clear.rectangle(0, 0, 40, 40, {0, 0, 63}, 0xc0U | (15U << 16U));
    over_clear.render(8);
    check(over_clear.at(5, 180).color == std::array<std::uint8_t, 3>{0, 0, 63}, "sur un point d'alpha 0 : pas de mélange");

    Scene depth;
    depth.rectangle(0, 0, 40, 40, {0, 0, 63}, 0xc0U | (15U << 16U), -one / 2);  // n'écrit pas sa profondeur
    depth.rectangle(0, 0, 40, 40, {0, 63, 0}, 0xc0U | (15U << 16U) | (1U << 24U), 0);  // autre identifiant
    depth.render(8);
    check(depth.at(5, 180).color[1] != 0, "translucide sans bit 11 : la profondeur reste, le suivant passe");
    Scene keep;
    keep.rectangle(0, 0, 40, 40, {0, 0, 63}, 0xc0U | 0x800U | (15U << 16U), -one / 2);
    keep.rectangle(0, 0, 40, 40, {0, 63, 0}, 0xc0U | (15U << 16U) | (1U << 24U), 0);
    keep.render(8);
    check(keep.at(5, 180).color[1] == 0, "bit 11 : la profondeur est écrite, le suivant, derrière, échoue");
}

void wireframe_and_alpha_test() {
    Scene scene;
    scene.rectangle(10, 100, 20, 110, {63, 63, 0}, 0xc0U);  // alpha 0 : fil de fer
    scene.render();
    check(scene.at(10, 85).alpha == 31 && scene.at(19, 85).alpha == 31 && scene.at(15, 82).alpha == 31 && scene.at(15, 91).alpha == 31 &&
              scene.at(15, 85).alpha == 0,
          "fil de fer : les bords seuls, à l'alpha 31");
    Scene test;
    test.registers.write(0x340 - 0x320, 20U | 0x60U, 0xffff'ffffU);  // 5 bits
    test.rectangle(0, 0, 40, 40, {63, 0, 0}, 0xc0U | (20U << 16U));
    test.rectangle(50, 0, 90, 40, {63, 0, 0}, 0xc0U | (21U << 16U));
    test.render(4);
    check(test.at(5, 180).alpha == 0 && test.at(60, 180).alpha == 21, "test alpha : dessiné si alpha > ALPHA_TEST_REF");
    Scene shadow;
    shadow.rectangle(0, 0, 40, 40, {63, 0, 0}, opaque | 0x30U);
    shadow.render();
    check(shadow.at(5, 180).alpha == 0, "masque d'ombre (mode 3, identifiant 0) : rien n'est dessiné");
    Scene segment;
    const auto start = segment.vertex(10, 100, {63, 0, 0});
    const auto end = segment.vertex(20, 110, {63, 0, 0});
    segment.polygon({start, end, end});  // segment : deux sommets égaux
    segment.render();
    unsigned drawn = 0;
    for (unsigned x = 0; x < 256; ++x)
        for (unsigned row = 0; row < 192; ++row) drawn += segment.at(x, row).alpha != 0 ? 1U : 0U;
    const auto fragments = rasterize(segment.ram, segment.ram.polygons.front(), false);
    check(fragments.size() == 10, "segment : 10 fragments, sans doublon aux sommets");
    check(drawn == 10 && segment.at(19, 82).alpha == 31 && segment.at(15, 86).alpha == 31 && segment.at(10, 91).alpha == 31,
          "segment : une ligne de 10 points, le sommet du bas exclu (edge_slope.hpp)");
    Scene dot;
    const auto v = dot.vertex(100, 100, {0, 63, 0});
    dot.polygon({v, dot.vertex(100, 100), dot.vertex(100, 100)});
    dot.render();
    check(dot.at(100, 92).color == std::array<std::uint8_t, 3>{0, 63, 0}, "polygone d'un point : un point, couleur du premier sommet");
    // Un demi-point d'aire, qui ne couvre aucun centre : un point.
    Scene tiny;
    tiny.polygon({tiny.vertex(100, 100, {0, 0, 63}), tiny.vertex(101, 100), tiny.vertex(100, 101)});
    const auto pieces = rasterize(tiny.ram, tiny.ram.polygons.front(), false);
    check(pieces.size() == 1 && pieces.front().x == 100 && pieces.front().y == 92 && pieces.front().color[2] == 63,
          "polygone sans centre couvert : un point, au premier sommet");
}

void interpolation_test() {
    Scene scene;
    const auto left = scene.vertex(0, 0, {0, 0, 0});
    const auto right = scene.vertex(64, 0, {62, 0, 0});
    const auto top = scene.vertex(64, 64, {62, 0, 0});
    const auto top_left = scene.vertex(0, 64, {0, 0, 0});
    scene.polygon({left, right, top, top_left});
    scene.render();
    check(scene.at(32, 160).color[0] == 31, "couleur interpolée : 31 au milieu, w égaux");
    Scene perspective;
    const auto l = perspective.vertex(0, 0, {0, 0, 0}, 0, one);
    const auto r = perspective.vertex(64, 0, {62, 0, 0}, 0, 3 * one);
    const auto t = perspective.vertex(64, 64, {62, 0, 0}, 0, 3 * one);
    const auto tl = perspective.vertex(0, 64, {0, 0, 0}, 0, one);
    perspective.polygon({l, r, t, tl});
    perspective.render();
    // a / w et 1 / w interpolés : (31 / 3) / (2 / 3) = 15,5.
    check(perspective.at(32, 160).color[0] == 15, "en perspective : 15 au milieu, w de 1 et 3");
    Scene far;  // w de 2^24 et 3 × 2^24 : réduits à 20 bits, sans débordement
    const auto fl = far.vertex(0, 0, {0, 0, 0}, 0, one << 12);
    const auto fr = far.vertex(64, 0, {62, 0, 0}, 0, (3 * one) << 12);
    const auto ft = far.vertex(64, 64, {62, 0, 0}, 0, (3 * one) << 12);
    const auto ftl = far.vertex(0, 64, {0, 0, 0}, 0, one << 12);
    far.polygon({fl, fr, ft, ftl});
    far.render();
    check(far.at(32, 160).color[0] == 15, "en perspective, w de 24 bits et plus : 15 au milieu");
    Scene both;  // deux bouts colorés : (32256 × 12288 × 20 + 33280 × 4096 × 62) / 532676608 = 30,7
    const auto bl = both.vertex(0, 0, {20, 0, 0}, 0, one);
    const auto br = both.vertex(64, 0, {62, 0, 0}, 0, 3 * one);
    const auto bt = both.vertex(64, 64, {62, 0, 0}, 0, 3 * one);
    const auto btl = both.vertex(0, 64, {20, 0, 0}, 0, one);
    both.polygon({bl, br, bt, btl});
    both.render();
    check(both.at(32, 160).color[0] == 30, "en perspective, deux bouts colorés : 30 au milieu");
    Scene w_depth;  // w en perspective : 1 / w interpolé, 1 / ((1 - t) / w0 + t / w1)
    w_depth.ram.swap_parameters = 2;
    w_depth.polygon({w_depth.vertex(0, 0, {63, 0, 0}, 0, one), w_depth.vertex(64, 0, {63, 0, 0}, 0, 3 * one),
                     w_depth.vertex(64, 64, {63, 0, 0}, 0, 3 * one), w_depth.vertex(0, 64, {63, 0, 0}, 0, one)});
    w_depth.render();
    // t = 33280 / 65536 : 4096 × 12288 × 65536 / 532676608 = 6192,4
    check(w_depth.at(32, 160).depth == 6192, "profondeur en W, en perspective : w interpolé par 1 / w");

    Scene depth;
    depth.rectangle(0, 0, 10, 10, {63, 0, 0}, opaque, 0);
    depth.rectangle(20, 0, 30, 10, {63, 0, 0}, opaque, one);
    depth.rectangle(40, 0, 50, 10, {63, 0, 0}, opaque, -one);
    depth.render();
    check(depth.at(5, 185).depth == 0x80'0000U && depth.at(25, 185).depth == 0xff'ffffU && depth.at(45, 185).depth == 0,
          "profondeur en Z : (z / w + 1) × 800000h, bornée à 24 bits");
    Scene w_buffer;
    w_buffer.ram.swap_parameters = 2;
    w_buffer.rectangle(0, 0, 10, 10, {63, 0, 0}, opaque, 0);
    w_buffer.rectangle(20, 0, 30, 10, {63, 0, 0}, opaque, 0, one << 10);  // w de 23 bits, réduit puis rétabli
    w_buffer.render();
    check(w_buffer.at(5, 185).depth == static_cast<std::uint32_t>(one) && w_buffer.at(25, 185).depth == 0x40'0000U,
          "profondeur en W (SWAP_BUFFERS bit 1) : w");
}

void rear_plane_test() {
    Scene scene;
    scene.vram.set_control(2, 0x93);  // C : emplacement 2, couleurs
    scene.vram.set_control(3, 0x9b);  // D : emplacement 3, profondeurs
    const auto rear = [&](unsigned x, unsigned y, std::uint16_t color, std::uint16_t depth) {
        scene.vram.write(Vram::texture, 0x4'0000U + (y * 256 + x) * 2, color, 2);
        scene.vram.write(Vram::texture, 0x6'0000U + (y * 256 + x) * 2, depth, 2);
    };
    rear(5, 7, 0x801f, 0x4000);
    rear(6, 7, 0x03e0, 0x0001);
    rear(7, 7, 0x0000, 0x7fff);
    rear(8, 7, 0x801f, 0xc000);  // bit 15 : brouillard, hors de la profondeur
    rear(4, 130, 0x83e0, 0x7fff);
    scene.registers.write(0x350 - 0x320, 9U << 24U, 0xffff'ffffU);  // identifiant 9
    scene.render(0x4000);
    check(scene.at(5, 7).color == std::array<std::uint8_t, 3>{63, 0, 0} && scene.at(5, 7).alpha == 31 && scene.at(5, 7).depth == 0x80'0000U &&
              scene.at(5, 7).polygon_id == 9 && scene.at(6, 7).alpha == 0 && scene.at(6, 7).depth == 0x200,
          "plan arrière en bitmap : couleur et alpha (bit 15) en emplacement 2, profondeur en 3, identifiant de CLEAR_COLOR");
    scene.registers.write(0x354 - 0x320, (250U << 24U) | (3U << 16U), 0xffff'0000U);  // CLRIMAGE_OFFSET : X 3, Y 250
    scene.render(0x4000);
    check(scene.at(2, 13).color == std::array<std::uint8_t, 3>{63, 0, 0}, "CLRIMAGE_OFFSET : bitmap décalé, et répété en bas");
    check(scene.at(8, 7).depth == 0, "CLRIMAGE_OFFSET : la ligne 7 vient de la ligne 1 du bitmap");
    scene.registers.write(0x354 - 0x320, 120U << 24U, 0xffff'0000U);  // Y 120 : la ligne 10 lit la 130
    scene.render(0x4000);
    check(scene.at(4, 10).color == std::array<std::uint8_t, 3>{0, 63, 0}, "CLRIMAGE_OFFSET : Y sur 8 bits");
    scene.registers.write(0x354 - 0x320, 0, 0xffff'0000U);
    scene.render(0x4000);
    check(scene.at(8, 7).depth == 0x80'0000U, "profondeur du bitmap : 15 bits, le bit 15 est le brouillard");
    scene.registers.write(0x354 - 0x320, 0, 0xffff'0000U);
    scene.rectangle(0, 0, 256, 192, {0, 0, 63}, opaque, 0);  // profondeur 800000h
    scene.render(0x4000);
    check(scene.at(5, 7).color[0] == 63 && scene.at(6, 7).alpha == 0 && scene.at(7, 7).color[2] == 63,
          "le polygone passe derrière un point du bitmap plus proche, ou à profondeur égale");
}

void sort_test() {
    // Deux translucides qui se chevauchent, d'identifiants différents : A (plus bas) avant B dans la RAM.
    Scene scene;
    scene.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);  // plan arrière noir, alpha 31
    scene.rectangle(0, 72, 20, 92, {63, 0, 0}, 0xc0U | (15U << 16U));   // lignes 100 à 119
    scene.rectangle(0, 82, 20, 102, {0, 0, 63}, 0xc0U | (15U << 16U) | (1U << 24U));  // lignes 90 à 109
    scene.render(8);
    check(scene.at(5, 105).color == std::array<std::uint8_t, 3>{31, 0, 15}, "tri par Y : B, plus haut, dessiné le premier");
    scene.ram.swap_parameters = 1;
    scene.render(8);
    check(scene.at(5, 105).color == std::array<std::uint8_t, 3>{15, 0, 31}, "SWAP_BUFFERS bit 0 : ordre de la RAM");
    Scene ties;  // même ligne du haut : la ligne du bas, puis l'ordre de la RAM
    ties.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);
    ties.rectangle(0, 72, 20, 102, {63, 0, 0}, 0xc0U | (15U << 16U));  // lignes 90 à 119
    ties.rectangle(0, 82, 20, 102, {0, 0, 63}, 0xc0U | (15U << 16U) | (1U << 24U));  // lignes 90 à 109
    ties.render(8);
    check(ties.at(5, 100).color == std::array<std::uint8_t, 3>{31, 0, 15}, "même ligne du haut : la plus courte d'abord");
    Scene tall;  // la ligne du haut d'abord : A (90 à 129) avant B (100 à 109)
    tall.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);
    tall.rectangle(0, 82, 20, 92, {0, 0, 63}, 0xc0U | (15U << 16U));   // B : lignes 100 à 109
    tall.rectangle(0, 62, 20, 102, {63, 0, 0}, 0xc0U | (15U << 16U) | (1U << 24U));  // A : lignes 90 à 129
    tall.render(8);
    check(tall.at(5, 105).color == std::array<std::uint8_t, 3>{15, 0, 31}, "tri par la ligne du haut avant la ligne du bas");
    Scene many;  // 40 translucides aux mêmes lignes : le tri garde l'ordre de la RAM
    many.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);
    for (unsigned index = 0; index < 40; ++index)
        many.rectangle(0, 82, 20, 102, {static_cast<std::uint8_t>(index * 3 % 64), static_cast<std::uint8_t>(index * 7 % 64), 0},
                       0xc0U | (15U << 16U) | (index << 24U));
    many.render(8);
    const auto sorted = many.at(5, 100).color;
    many.ram.swap_parameters = 1;
    many.render(8);
    check(sorted == many.at(5, 100).color, "tri stable : 40 polygones égaux restent dans l'ordre de la RAM");
    Scene same;
    same.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);
    same.rectangle(0, 82, 20, 102, {63, 0, 0}, 0xc0U | (15U << 16U));
    same.rectangle(0, 82, 20, 102, {0, 0, 63}, 0xc0U | (15U << 16U) | (1U << 24U));
    same.render(8);
    check(same.at(5, 100).color == std::array<std::uint8_t, 3>{15, 0, 31}, "mêmes lignes : l'ordre de la RAM");
}

// Deux translucides du même identifiant ne se mêlent qu'une fois (GBATEK,
// « Anti-Aliasing ») ; d'identifiants différents, deux fois.
void same_id_test() {
    const auto overlap = [](unsigned second_id, std::uint32_t display_control) {
        Scene scene;
        scene.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);  // plan arrière noir, alpha 31
        scene.rectangle(0, 82, 20, 102, {63, 0, 0}, 0xc0U | (15U << 16U) | (5U << 24U));
        scene.rectangle(0, 82, 20, 102, {0, 0, 63}, 0xc0U | (15U << 16U) | (second_id << 24U));
        scene.render(display_control);
        const auto first = scene.at(5, 100).color;
        scene.render(display_control);
        check(scene.at(5, 100).color == first, "image suivante : les identifiants repartent du plan arrière");
        return first;
    };
    check(overlap(5, 8) == std::array<std::uint8_t, 3>{31, 0, 0}, "même identifiant : le second translucide ne se mêle pas");
    check(overlap(6, 8) == std::array<std::uint8_t, 3>{15, 0, 31}, "autre identifiant : mêlé deux fois");
    check(overlap(5, 0) == std::array<std::uint8_t, 3>{63, 0, 0} && overlap(6, 0) == std::array<std::uint8_t, 3>{0, 0, 63},
          "sans mélange aussi : le premier reste");
}

void line_test() {
    Scene scene;
    scene.rectangle(0, 191, 2, 192, {63, 32, 10});
    scene.render();
    std::array<std::uint16_t, Renderer::width> line{};
    scene.renderer.line(0, line);
    check(line[0] == (31U | (16U << 5U) | (5U << 10U)) && line[1] == line[0] && line[2] == Renderer::transparent,
          "ligne en BGR555 (6 bits ramenés à 5), points d'alpha 0 vides");
}

} // namespace

// Divisions par l'inverse en double (exact_division.hpp) : le quotient de `/`,
// au bit près, sur des valeurs tirées au hasard, aux bords des quotients et
// aux limites annoncées.
void exact_division_test() {
    std::uint64_t seed = 0x9e37'79b9'7f4a'7c15ULL;
    const auto next = [&](std::int64_t limit) {
        seed ^= seed << 13U;
        seed ^= seed >> 7U;
        seed ^= seed << 17U;
        return static_cast<std::int64_t>(seed % static_cast<std::uint64_t>(limit));
    };
    const auto truncated = [](std::int64_t n, std::int64_t d) {
        return std::int64_t{truncated_quotient(static_cast<double>(n), 1.0 / static_cast<double>(d))} == n / d;
    };
    constexpr auto limit = std::int64_t{1} << 51U;
    bool same = true;
    for (int round = 0; round < 1'000'000 && same; ++round) {
        const auto d = next(std::int64_t{1} << (1 + next(36))) + 1;
        const auto largest = d < 0x10'0000 ? d * 0x7fff'ffff : limit - 1;  // le quotient tient sur 32 bits
        auto n = round % 4 == 0 ? largest - next(1000) % largest : next(largest);
        if (round % 3 == 0) n = std::min(largest, n / d * d + next(3) - 1);  // autour d'un multiple
        same = truncated(n, d) && truncated(-n, d) && truncated(n, -d);
    }
    check(same && truncated(0, 7) && truncated(-14, 7) && truncated(-13, 7) && truncated(13, 7),
          "division par l'inverse : le quotient de /, tronqué vers zéro");
    for (int round = 0; round < 1'000'000 && same; ++round) {
        // Comme w en perspective : w_a × w_b × 2^16 / ((1 - t) × w_b + t × w_a).
        const auto range = std::int64_t{1} << (1 + next(20));
        const auto a = range - next(range);
        const auto b = round % 3 == 0 ? range : range - next(range);
        const auto t = round % 5 == 0 ? 0 : next(65'537);
        const auto d = (65'536 - t) * b + t * a;
        same = large_quotient(static_cast<double>(a * b), static_cast<double>(d), 1.0 / static_cast<double>(d)) == a * b * 65'536 / d;
    }
    check(same, "grande division par l'inverse : corrigée par son reste");
}

int main() {
    clear_test();
    coverage_test();
    depth_test();
    translucency_test();
    wireframe_and_alpha_test();
    interpolation_test();
    rear_plane_test();
    sort_test();
    same_id_test();
    line_test();
    exact_division_test();
    return 0;
}
