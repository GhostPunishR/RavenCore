#include "gpu/raster/rasterizer.hpp"
#include "render_scene.hpp"

#include "check.hpp"

#include <algorithm>
#include <cstdint>

// Marquage des contours et taille des polygones, d'après GBATEK
// (« EDGE_COLOR », « Polygon Size »). EDGE_COLOR 1 (identifiants 8 à 15) est
// rouge, 2 (16 à 23) vert ; les carrés sont blancs.
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t edges = 0x20;
const Color white{63, 63, 63};
const Color red{63, 0, 0};
const Color green{0, 63, 0};

void colors(RenderScene& scene) {
    scene.registers.write(0x330 - 0x320, 0x001f'0000U, 0xffff'0000U);       // couleur 1 : rouge
    scene.registers.write(0x334 - 0x320, 0x03e0U, 0xffffU);                 // couleur 2 : vert
}

void marking_test() {
    RenderScene scene;
    colors(scene);
    scene.rectangle(10, 10, 20, 20, opaque_attributes(8));  // lignes 172 à 181, colonnes 10 à 19
    scene.render(edges);
    check(scene.at(10, 176).color == red && scene.at(19, 176).color == red && scene.at(15, 172).color == red && scene.at(15, 181).color == red,
          "bords d'un polygone opaque : EDGE_COLOR[identifiant / 8]");
    check(scene.at(15, 176).color == white && scene.at(9, 176).alpha == 0, "intérieur et plan arrière intacts");
    scene.render(0);
    check(scene.at(10, 176).color == white, "DISP3DCNT bit 5 à 0 : pas de contour");

    RenderScene same;  // deux carrés voisins de même identifiant : pas de contour entre eux
    colors(same);
    same.rectangle(10, 10, 20, 20, opaque_attributes(8));
    same.rectangle(20, 10, 30, 20, opaque_attributes(8));
    same.render(edges);
    check(same.at(19, 176).color == white && same.at(20, 176).color == white && same.at(10, 176).color == red,
          "voisin de même identifiant : pas de contour");

    RenderScene depth;  // identifiants différents : contour du seul polygone le plus proche
    colors(depth);
    depth.rectangle(10, 10, 20, 20, opaque_attributes(8));
    depth.rectangle(20, 10, 30, 20, opaque_attributes(16), white, -2048);
    depth.render(edges);
    check(depth.at(19, 176).color == white && depth.at(20, 176).color == green, "contour si la profondeur du bord est plus petite que celle du voisin");

    RenderScene level;  // identifiants différents à la même profondeur : pas de contour
    colors(level);
    level.rectangle(10, 10, 20, 20, opaque_attributes(8));
    level.rectangle(20, 10, 30, 20, opaque_attributes(16));
    level.render(edges);
    check(level.at(19, 176).color == white && level.at(20, 176).color == white && level.at(10, 176).color == red,
          "voisin à la même profondeur : pas de contour (strictement plus proche)");

    RenderScene translucent;  // les translucides ne marquent pas de bord
    colors(translucent);
    translucent.rectangle(10, 10, 20, 20, 0xc0U | (15U << 16U) | (8U << 24U));
    translucent.render(edges | 8);
    check(translucent.at(10, 176).color == white, "polygone translucide : pas de contour");
}

void border_test() {
    RenderScene scene;  // carré contre le bord gauche : le voisin est le plan arrière
    colors(scene);
    scene.rectangle(0, 10, 10, 20, opaque_attributes(8));
    scene.registers.write(0x350 - 0x320, 8U << 24U, 0xffff'ffffU);  // plan arrière d'identifiant 8
    scene.render(edges);
    check(scene.at(0, 176).color == white, "bord de l'écran, plan arrière de même identifiant : pas de contour");
    scene.registers.write(0x350 - 0x320, 0, 0xffff'ffffU);
    scene.render(edges);
    check(scene.at(0, 176).color == red, "bord de l'écran, plan arrière d'un autre identifiant : contour");
    // Plan arrière en bitmap, au plus loin à l'écran, et CLEAR_DEPTH à 0 : hors
    // de l'écran, le voisin est plus proche que le carré.
    scene.vram.set_control(2, 0x93);
    scene.vram.set_control(3, 0x9b);
    for (unsigned y = 0; y < 192; ++y)
        for (unsigned x = 0; x < 256; ++x) scene.vram.write(Vram::texture, 0x6'0000U + (y * 256 + x) * 2, 0x7fff, 2);
    scene.render(edges | 0x4000);
    check(scene.at(0, 176).color == red, "plan arrière en bitmap, CLEAR_DEPTH au plus loin : contour au bord de l'écran");
    scene.registers.write(0x354 - 0x320, 0, 0xffffU);
    scene.render(edges | 0x4000);
    check(scene.at(0, 176).color == white && scene.at(9, 176).color == red,
          "hors de l'écran, la profondeur est celle de CLEAR_DEPTH : plus proche, pas de contour");

    RenderScene corner;  // hors de l'écran, l'identifiant est celui du plan arrière, pas d'un point de l'écran
    colors(corner);
    corner.registers.write(0x350 - 0x320, 8U << 24U, 0xffff'ffffU);
    corner.rectangle(0, 182, 10, 192, opaque_attributes(16), white, 2048);  // en haut à gauche, plus loin
    corner.rectangle(0, 10, 10, 20, opaque_attributes(8));
    corner.render(edges);
    check(corner.at(0, 176).color == white, "voisin hors de l'écran : identifiant de CLEAR_COLOR");
}

void flags_test() {
    RenderScene scene;  // opaque, puis translucide par-dessus : le drapeau de bord et l'identifiant restent
    scene.rectangle(10, 10, 20, 20, opaque_attributes(8));
    scene.rectangle(5, 5, 25, 25, 0xc0U | (15U << 16U) | (16U << 24U), white, -2048);
    scene.render(8);
    check(scene.at(10, 176).edge && scene.at(10, 176).polygon_id == 8 && !scene.at(5, 176).edge,
          "point translucide : ni drapeau de bord, ni identifiant");
    RenderScene cover;  // un opaque dont l'intérieur couvre le bord d'un autre efface le drapeau
    cover.rectangle(10, 10, 20, 20, opaque_attributes(8));
    cover.rectangle(5, 5, 15, 25, opaque_attributes(16), white, -2048);
    cover.render(0);
    check(!cover.at(10, 176).edge && cover.at(10, 176).polygon_id == 16 && cover.at(19, 176).edge, "intérieur opaque : drapeau effacé");
}

// Quadrilatère au bord droit oblique : de x = 10 (ligne 0) à x = 20 (ligne
// 10) ; au centre de la ligne r, le bord est en x = 10,5 + r.
void slanted(RenderScene& scene, std::uint32_t attributes) { scene.polygon({{0, 192}, {10, 192}, {20, 182}, {0, 182}}, attributes); }

void size_test() {
    RenderScene scene;
    slanted(scene, opaque_attributes(8));
    const auto& polygon = scene.ram.polygons.front();
    int small = -1;
    int full = -1;
    for (const auto& fragment : rasterize(scene.ram, polygon, false, false))
        if (fragment.y == 3) small = std::max(small, fragment.x);
    for (const auto& fragment : rasterize(scene.ram, polygon, false, true))
        if (fragment.y == 3) full = std::max(full, fragment.x);
    check(small == 12 && full == 13, "pleine taille : le point que touche le bord droit oblique est compris");
    // Bord gauche oblique, de x = 0 (ligne 0) à x = 5 (ligne 10) : en x = 0,75 à la ligne 1.
    RenderScene left;
    left.polygon({{0, 192}, {20, 192}, {20, 182}, {5, 182}}, opaque_attributes(8));
    int small_left = 99;
    int full_left = 99;
    for (const auto& fragment : rasterize(left.ram, left.ram.polygons.front(), false, false))
        if (fragment.y == 1) small_left = std::min(small_left, fragment.x);
    for (const auto& fragment : rasterize(left.ram, left.ram.polygons.front(), false, true))
        if (fragment.y == 1) full_left = std::min(full_left, fragment.x);
    check(small_left == 1 && full_left == 0, "pleine taille : le point que touche le bord gauche oblique est compris");

    RenderScene vertical;  // bord droit vertical en x = 10 : exclu même en pleine taille
    vertical.rectangle(0, 182, 10, 192, opaque_attributes(8));
    int right = -1;
    for (const auto& fragment : rasterize(vertical.ram, vertical.ram.polygons.front(), false, true)) right = std::max(right, fragment.x);
    check(right == 9, "pleine taille : bord droit vertical exclu");

    const auto covered = [](std::uint32_t attributes, std::uint32_t display_control) {
        RenderScene test;
        slanted(test, attributes);
        test.render(display_control);
        return test.at(13, 3).alpha != 0;
    };
    check(!covered(opaque_attributes(8), 0) && covered(opaque_attributes(8), edges) && covered(opaque_attributes(8), 0x10),
          "opaque : petite taille, pleine avec les contours ou l'anticrénelage");
    const auto translucent = 0xc0U | (15U << 16U);
    check(!covered(translucent, 0) && covered(translucent, 8), "translucide : pleine taille avec le mélange seulement");
    check(covered(0xc0U, 0), "fil de fer : pleine taille");
}

} // namespace

int main() {
    marking_test();
    border_test();
    flags_test();
    size_test();
    return 0;
}
