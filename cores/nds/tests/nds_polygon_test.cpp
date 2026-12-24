#include "ppu/geometry/geometry_engine.hpp"

#include "check.hpp"

#include <cstdint>
#include <initializer_list>

// Des sommets aux polygones, d'après GBATEK (« DS 3D Polygon Attributes », «
// DS 3D Polygon Definitions by Vertices », « DS 3D Texture Coordinates », «
// DS 3D Display Control ») : commandes envoyées à leurs ports, matrices à
// l'identité sauf mention, viewport plein écran (0, 0, 255, 191).
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::geometry;
using ravenemu::testing::check;

constexpr std::uint32_t all = 0xffff'ffffU;
constexpr std::int32_t fixed(double value) { return static_cast<std::int32_t>(value * 4096); }
constexpr std::uint32_t pack(double low, double high) {
    return (static_cast<std::uint32_t>(fixed(low)) & 0xffffU) | (static_cast<std::uint32_t>(fixed(high)) << 16U);
}
constexpr std::uint32_t port(unsigned command) { return command * 4U; }
constexpr unsigned mtx_mode = 0x10, mtx_load_4x4 = 0x16, mtx_load_4x3 = 0x17, mtx_trans = 0x1c, color = 0x20, texcoord = 0x22, vtx_16 = 0x23,
                   vtx_10 = 0x24, vtx_xy = 0x25, vtx_xz = 0x26, vtx_yz = 0x27, vtx_diff = 0x28, polygon_attr = 0x29, teximage_param = 0x2a,
                   begin_vtxs = 0x40, swap_buffers = 0x50, viewport = 0x60, pos_test = 0x71;
constexpr std::uint32_t both_faces = 0xc0U | (31U << 16U);

struct Bench {
    GeometryEngine engine;
    Cycles now{};

    void send(unsigned command, std::initializer_list<std::uint32_t> parameters = {0}) {
        for (const auto parameter : parameters) engine.write(port(command), parameter, all, now);
        now += 1000;
        engine.run(now);
    }
    void vertex(double x, double y, double z = 0) { send(vtx_16, {pack(x, y), pack(z, 0)}); }
    void begin(unsigned primitive, std::uint32_t attributes = both_faces) {
        send(polygon_attr, {attributes});
        send(begin_vtxs, {primitive});
    }
    [[nodiscard]] const PolygonRam& ram() const { return engine.polygons().building(); }
    [[nodiscard]] const Vertex& vertex_of(std::size_t polygon, unsigned index) const {
        return ram().vertices[ram().polygons[polygon].vertices[index]];
    }
};

void triangle_test() {
    Bench bench;
    for (int vertex = 0; vertex < 3; ++vertex) bench.vertex(0.5 * vertex, 0.25 * vertex);
    check(bench.ram().polygons.empty() && bench.ram().vertices.empty(), "sommets avant tout BEGIN_VTXS : ignorés");
    bench.begin(0);
    bench.send(color, {31U | (1U << 5U)});  // rouge 31, vert 1, bleu 0
    bench.send(texcoord, {16U | (32U << 16U)});
    bench.vertex(0, 0);
    bench.send(polygon_attr, {0x80});  // pour la prochaine liste seulement
    bench.vertex(0.5, 0);
    bench.vertex(0, 0.5);
    check(bench.ram().polygons.size() == 1 && bench.ram().vertices.size() == 3 && bench.engine.read(0x204, bench.now) == (1U | (3U << 16U)),
          "un triangle : 1 polygone, 3 sommets (RAM_COUNT)");
    const auto& polygon = bench.ram().polygons[0];
    check(polygon.attributes == both_faces && polygon.count == 3 && !polygon.clockwise, "attributs du BEGIN_VTXS, face avant");
    const auto& first = bench.vertex_of(0, 0);
    check(first.color == std::array<std::uint8_t, 3>{63, 3, 0} && first.s == 16 && first.t == 32,
          "COLOR : 5 bits étendus à 6 (31 → 63, 1 → 3, 0 → 0) ; TEXCOORD");
    check(first.screen_x == 128 && first.screen_y == 96 && bench.vertex_of(0, 1).screen_x == 192 && bench.vertex_of(0, 2).screen_y == 144 &&
              first.clip == std::array<std::int32_t, 4>{0, 0, 0, fixed(1)},
          "écran : (xx + ww) × largeur / 2ww, (0, 0) en bas à gauche");
}

void vertex_formats_test() {
    Bench bench;
    bench.begin(1);
    bench.send(vtx_10, {64U | (0x3c0U << 10U) | (32U << 20U)});  // 1,0 ; -1,0 ; 0,5 (6 bits de fraction)
    const auto& a = bench.ram().vertices;
    bench.send(vtx_xy, {pack(0.25, 0.5)});
    bench.send(vtx_xz, {pack(-0.25, 0.75)});
    bench.send(vtx_diff, {1U | (0x3ffU << 10U) | (8U << 20U)});  // +1, -1, +8 unités de 12 bits
    check(a.size() == 4, "quatre sommets, un quadrilatère");
    const auto clip = [&](unsigned index) { return bench.vertex_of(0, index).clip; };
    check(clip(0)[0] == fixed(1) && clip(0)[1] == fixed(-1) && clip(0)[2] == fixed(0.5), "VTX_10");
    check(clip(1)[0] == fixed(0.25) && clip(1)[1] == fixed(0.5) && clip(1)[2] == fixed(0.5), "VTX_XY : z gardé");
    check(clip(2)[0] == fixed(-0.25) && clip(2)[1] == fixed(0.5) && clip(2)[2] == fixed(0.75), "VTX_XZ : y gardé");
    check(clip(3)[0] == fixed(-0.25) + 1 && clip(3)[1] == fixed(0.5) - 1 && clip(3)[2] == fixed(0.75) + 8, "VTX_DIFF : 9 bits de fraction ÷ 8");
    bench.begin(1);
    bench.send(vtx_yz, {pack(0.125, 0.25)});
    bench.send(pos_test, {pack(0.5, 0.5), pack(-0.5, 0)});
    bench.send(vtx_xy, {pack(0, 0)});
    bench.send(vtx_16, {pack(0, 0), 0});
    bench.send(vtx_16, {pack(0, 0), 0});
    check(bench.vertex_of(1, 0).clip[1] == fixed(0.125) && bench.vertex_of(1, 0).clip[0] == fixed(-0.25) + 1,
          "VTX_YZ : x gardé");
    check(bench.vertex_of(1, 1).clip[2] == fixed(-0.5), "POS_TEST remplace le dernier sommet : VTX_XY garde son z");
}

void culling_test() {
    Bench bench;
    bench.begin(0, 0x80U | (31U << 16U));  // face avant seule
    bench.vertex(0, 0);
    bench.vertex(0, 0.5);  // sens des aiguilles d'une montre : face arrière
    bench.vertex(0.5, 0);
    check(bench.ram().polygons.empty(), "face arrière cachée par POLYGON_ATTR bit 6");
    bench.begin(0, 0x40U | (31U << 16U));
    bench.vertex(0, 0);
    bench.vertex(0, 0.5);
    bench.vertex(0.5, 0);
    check(bench.ram().polygons.size() == 1 && bench.ram().polygons[0].clockwise, "face arrière gardée par le bit 6, marquée");
    bench.begin(0, 31U << 16U);  // aucune face
    bench.vertex(0, 0);
    bench.vertex(0.5, 0.5);
    bench.vertex(0.5, 0.5);
    check(bench.ram().polygons.size() == 2, "segment (aire nulle) : toujours gardé, sans face");
}

// Le sens vient des trois premiers sommets, en 3D : ici alignés à l'écran, à
// une unité près (1/32 de point) pour le deuxième.
void winding_test() {
    constexpr double unit = 1.0 / 4096;
    // w de 1, puis de 2^30 : le déterminant dépasse alors 64 bits.
    for (const auto w : {1U << 12U, 1U << 30U}) {
        const auto quad = [&](std::uint32_t attributes, double x, double y) {
            Bench bench;
            bench.send(mtx_mode, {0});
            bench.send(mtx_load_4x4, {w, 0, 0, 0, 0, w, 0, 0, 0, 0, w, 0, 0, 0, 0, w});
            bench.begin(1, attributes);
            bench.vertex(-0.5, 0.5);
            bench.vertex(x, y);
            bench.vertex(0.5, -0.5);
            bench.vertex(0.5, 0.5);
            return bench.ram().polygons;
        };
        check(quad(both_faces, unit, 0).at(0).clockwise && !quad(both_faces, -unit, 0).at(0).clockwise,
              "sens des trois premiers sommets, avant l'arrondi à l'écran");
        check(quad(0x80U | (31U << 16U), unit, 0).empty() && quad(0x80U | (31U << 16U), -unit, 0).size() == 1, "la face cachée suit le même sens");
        check(!quad(both_faces, -0.5, 0.5).at(0).clockwise && quad(0x40U | (31U << 16U), -0.5, 0.5).empty(),
              "deux premiers sommets confondus : le sens de l'aire à l'écran");
    }
    Bench largest;  // tout l'écran, avec le plus grand w
    largest.send(mtx_mode, {0});
    largest.send(mtx_load_4x4, {0x7fff'ffffU, 0, 0, 0, 0, 0x7fff'ffffU, 0, 0, 0, 0, 0x7fff'ffffU, 0, 0, 0, 0, 0x7fff'ffffU});
    largest.begin(1, 0x80U | (31U << 16U));
    for (const auto& [x, y] : {std::pair{-1.0, 1.0}, {-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}}) largest.vertex(x, y);
    check(largest.ram().polygons.size() == 1 && !largest.ram().polygons[0].clockwise, "coordonnées de 32 bits : le même sens");
}

void strips_test() {
    Bench bench;
    bench.begin(2, 0x80U | (31U << 16U));  // bande de triangles, face avant seule
    for (const auto& [x, y] : {std::pair{-0.5, 0.5}, {-0.5, -0.5}, {0.0, 0.5}, {0.0, -0.5}, {0.5, 0.5}}) bench.vertex(x, y);
    check(bench.ram().polygons.size() == 3 && bench.ram().vertices.size() == 5,
          "bande de triangles : un sur deux retourné, tous de face ; sommets partagés (5)");
    check(bench.ram().polygons[1].vertices == std::array<std::uint16_t, 10>{1, 2, 3}, "le deuxième reprend les sommets 1 et 2");

    Bench quads;
    quads.begin(3);
    for (const auto& [x, y] : {std::pair{-0.5, 0.5}, {-0.5, -0.5}, {0.0, 0.5}, {0.0, -0.5}, {0.5, 0.5}, {0.5, -0.5}}) quads.vertex(x, y);
    check(quads.ram().polygons.size() == 2 && quads.ram().vertices.size() == 6 && !quads.ram().polygons[0].clockwise,
          "bande de quadrilatères : 2 quadrilatères, 6 sommets, de face");
    check(quads.vertex_of(0, 2).clip[0] == 0 && quads.vertex_of(0, 2).clip[1] == fixed(-0.5) && quads.vertex_of(1, 0).clip[0] == 0 &&
              quads.ram().polygons[1].vertices[0] == quads.ram().polygons[0].vertices[3],
          "ordre v0, v1, v3, v2 ; le suivant reprend v2 et v3");

    Bench clipped;
    clipped.begin(2);
    // v2 dehors : les trois premiers triangles, coupés, écrivent chacun leurs 4
    // sommets ; le 4e, entier, suit un coupé et écrit les siens (3) ; le 5e
    // partage deux sommets avec le 4e (1).
    for (const auto& [x, y] : {std::pair{-0.5, 0.5}, {-0.5, -0.5}, {2.0, 0.5}, {0.0, -0.5}, {0.5, 0.5}, {0.5, -0.5}, {0.75, 0.5}})
        clipped.vertex(x, y);
    check(clipped.ram().polygons.size() == 5 && clipped.ram().vertices.size() == 4 + 4 + 4 + 3 + 1,
          "triangles coupés : tous leurs sommets en RAM ; le suivant d'un coupé ne partage rien");
}

void clipping_test() {
    Bench bench;
    bench.begin(0);
    bench.send(color, {0});
    bench.vertex(0, 0);
    bench.send(color, {31});
    bench.vertex(2, 0);  // à droite du volume
    bench.send(color, {0});
    bench.vertex(0, 0.5);
    const auto& polygon = bench.ram().polygons[0];
    check(polygon.count == 4 && bench.ram().vertices.size() == 4, "un sommet dehors : remplacé par deux");
    const auto& edge = bench.vertex_of(0, 1);
    check(edge.clip[0] == fixed(1) && edge.clip[1] == 0 && edge.screen_x == 256 && edge.color[0] == 31,
          "intersection au bord droit, couleur interpolée");
    check(bench.vertex_of(0, 2).clip[0] == fixed(1) && bench.vertex_of(0, 2).clip[1] == fixed(0.25), "seconde intersection");
    bench.begin(0);
    bench.vertex(2, 0);
    bench.vertex(3, 0);
    bench.vertex(2, 0.5);
    check(bench.ram().polygons.size() == 1, "tout dehors : rien en RAM");
    bench.begin(0);  // plan lointain : z > w
    bench.vertex(0, 0, 0);
    bench.vertex(0.5, 0, 2);
    bench.vertex(0, 0.5, 0);
    check(bench.ram().polygons.size() == 1, "coupant le plan lointain : caché sans POLYGON_ATTR bit 12");
    bench.begin(0, both_faces | 0x1000U);
    bench.vertex(0, 0, 0);
    bench.vertex(0.5, 0, 2);
    bench.vertex(0, 0.5, 0);
    bench.begin(0);  // plan proche : toujours découpé
    bench.vertex(0, 0, 0);
    bench.vertex(0.5, 0, -2);
    bench.vertex(0, 0.5, 0);
    check(bench.ram().polygons.size() == 3 && bench.ram().polygons[1].count == 4 && bench.ram().polygons[2].count == 4,
          "avec le bit 12 : découpé ; plan proche : découpé");
    bench.begin(0);  // sous le bas du volume : y < -w
    bench.vertex(0, 0);
    bench.vertex(0.5, 0);
    bench.vertex(0, -2);
    check(bench.ram().polygons.size() == 4 && bench.ram().polygons[3].count == 4 && bench.vertex_of(3, 2).clip[1] == fixed(-1),
          "bas du volume : découpé à y = -w");
}

// Quadrilatère croisé, forme « interdite » pour GBATEK (« Prohibited Quad
// shapes »). Ses arêtes coupent plusieurs faces : découpé, il aurait 11 sommets,
// un de plus qu'un polygone n'en garde.
void crossed_quad_test() {
    Bench bench;
    bench.begin(1, both_faces | 0x1000U);  // gardé même s'il coupe le plan lointain
    bench.vertex(-2.17578125, -6.68115234375, 6.07080078125);
    bench.vertex(0.56640625, 3.02587890625, -0.513916015625);
    bench.vertex(-5.548828125, -7.55224609375, 5.41259765625);
    bench.vertex(3.21484375, 3.348876953125, -5.76025390625);
    check(bench.ram().polygons.empty() && bench.ram().vertices.empty(), "quadrilatère croisé, 11 sommets une fois découpé : non gardé");
    bench.vertex(-0.5, 0.5);
    bench.vertex(-0.5, -0.5);
    bench.vertex(0.5, -0.5);
    bench.vertex(0.5, 0.5);
    check(bench.ram().polygons.size() == 1 && bench.ram().polygons[0].count == 4, "le quadrilatère suivant reste gardé");
}

void viewport_test() {
    Bench bench;
    bench.send(viewport, {10U | (20U << 8U) | (109U << 16U) | (119U << 24U)});
    bench.begin(0);
    bench.vertex(0, 0);
    bench.vertex(1, 0);
    bench.vertex(0, 1);
    check(bench.vertex_of(0, 0).screen_x == 60 && bench.vertex_of(0, 0).screen_y == 70 && bench.vertex_of(0, 1).screen_x == 110,
          "viewport 10, 20, 109, 119 : 100 points de large et de haut");
}

void viewport_rounding_test() {
    Bench bench;
    bench.begin(0);
    bench.vertex(0, 0.5);
    bench.vertex(0.5, 1.0 / 3);
    bench.vertex(0, -1.0 / 3);
    // GBATEK ne dit pas comment Y s'arrondit : la console tronque de haut en bas,
    // donc depuis le bas du viewport le quotient s'arrondit vers le haut.
    check(bench.vertex_of(0, 0).screen_y == 144 && bench.vertex_of(0, 1).screen_y == 128 && bench.vertex_of(0, 2).screen_y == 65,
          "Y du viewport : exact s'il tombe juste, sinon arrondi vers le haut");
}

void one_dot_test() {
    Bench bench;
    bench.begin(0);
    bench.vertex(0, 0);
    bench.vertex(0.001, 0);
    bench.vertex(0, -0.001);  // un seul point à l'écran : Y se tronque de haut en bas
    bench.engine.write(0x210, 0, all, bench.now);  // DISP_1DOT_DEPTH : 0, tout de suite
    bench.begin(0);
    bench.vertex(0, 0);
    bench.vertex(0.001, 0);
    bench.vertex(0, -0.001);
    check(bench.ram().polygons.size() == 1, "point plus loin que DISP_1DOT_DEPTH : caché");
    bench.begin(0, both_faces | 0x2000U);
    bench.vertex(0, 0);
    bench.vertex(0.001, 0);
    bench.vertex(0, -0.001);
    check(bench.ram().polygons.size() == 2, "POLYGON_ATTR bit 13 : gardé");
    bench.engine.write(0x210, 8, all, bench.now);  // 1,0 avec 3 bits de fraction : w = 1,0 n'est pas plus loin
    bench.begin(0);
    bench.vertex(0, 0);
    bench.vertex(0.001, 0);
    bench.vertex(0, -0.001);
    check(bench.ram().polygons.size() == 3, "DISP_1DOT_DEPTH en 12.3, w en 20.12");
}

void texture_coordinates_test() {
    Bench bench;
    bench.send(mtx_mode, {3});
    bench.send(mtx_trans, {static_cast<std::uint32_t>(fixed(1)), static_cast<std::uint32_t>(fixed(2)), 0});
    bench.send(teximage_param, {1U << 30U});  // mode 1 : au TEXCOORD
    bench.begin(0);
    bench.send(texcoord, {16U | (32U << 16U)});
    bench.vertex(0, 0);
    bench.send(teximage_param, {3U << 30U});  // mode 3 : au VTX, matrice de texture = translation
    bench.send(texcoord, {16U | (32U << 16U)});
    bench.vertex(0.5, 0);
    bench.vertex(0, 0.5);
    check(bench.vertex_of(0, 0).s == 17 && bench.vertex_of(0, 0).t == 34, "mode 1 : (S, T, 1/16, 1/16) × matrice");
    // La dernière ligne de la matrice est remplacée par S et T : la translation
    // de la matrice de texture ne compte pas.
    check(bench.vertex_of(0, 1).s == 8 + 16 && bench.vertex_of(0, 1).t == 32,
          "mode 3 : (x, y, z) × matrice, plus S et T de la dernière TEXCOORD");
    check(bench.ram().polygons[0].texture == (3U << 30U), "TEXIMAGE_PARAM du polygone complété");

    // Mode 1 avec m[8] : la troisième ligne compte aussi (1/16 × m[8]).
    Bench third;
    third.send(mtx_mode, {3});
    third.send(mtx_load_4x3, {std::uint32_t(fixed(1)), 0, 0, 0, std::uint32_t(fixed(1)), 0, std::uint32_t(fixed(2)), 0, std::uint32_t(fixed(1)),
                              std::uint32_t(fixed(1)), std::uint32_t(fixed(2)), 0});
    third.send(teximage_param, {1U << 30U});
    third.begin(0);
    third.send(texcoord, {16U | (32U << 16U)});
    third.vertex(0, 0);
    third.vertex(0.5, 0);
    third.vertex(0, 0.5);
    check(third.vertex_of(0, 0).s == 16 + 2 + 1 && third.vertex_of(0, 0).t == 32 + 2, "mode 1 : S × m[0] + T × m[4] + m[8] / 16 + m[12] / 16");
}

void swap_and_overflow_test() {
    Bench bench;
    bench.begin(0);
    for (int triangle = 0; triangle < 2049; ++triangle)
        for (const auto xy : {pack(0, 0), pack(0.5, 0), pack(0, 0.5)}) {  // VTX_16 : x et y, puis z
            bench.engine.write(port(vtx_16), xy, all, bench.now);
            bench.engine.write(port(vtx_16), 0, all, bench.now);
        }
    bench.now += 1'000'000;
    bench.engine.run(bench.now);
    check(bench.ram().polygons.size() == 2048 && bench.ram().vertices.size() == 6144 && bench.engine.overflow(),
          "RAM pleine : 2048 polygones, 6144 sommets, débordement signalé");
    bench.engine.acknowledge_overflow();
    bench.send(swap_buffers, {3});
    bench.engine.on_vblank(bench.now);
    bench.now += 1000;
    check(bench.engine.polygons().rendering().polygons.size() == 2048 && bench.ram().polygons.empty() &&
              bench.engine.read(0x204, bench.now) == 0 && !bench.engine.overflow(),
          "SWAP_BUFFERS au V-Blank : le jeu rempli passe au rendu, l'autre est vide");
    check(bench.ram().swap_parameters == 3 && bench.engine.polygons().rendering().swap_parameters == 0,
          "les bits du SWAP_BUFFERS valent pour les commandes suivantes");

    // Une bande coupée par SWAP_BUFFERS : ses sommets sont dans l'autre jeu.
    Bench strip;
    strip.begin(2);
    strip.vertex(-0.5, 0.5);
    strip.vertex(-0.5, -0.5);
    strip.vertex(0, 0.5);
    strip.send(swap_buffers, {0});
    strip.engine.on_vblank(strip.now);
    strip.now += 1000;
    strip.vertex(0, -0.5);
    check(strip.ram().polygons.size() == 1 && strip.ram().vertices.size() == 3, "après l'échange : tous les sommets écrits");

    // Au bord de la RAM des sommets, une bande partage encore les siens.
    Bench edge;
    edge.begin(1);
    for (int quad = 0; quad < 1535; ++quad)
        for (const auto& [x, y] : {std::pair{0.0, 0.0}, {0.0, -0.5}, {0.5, -0.5}, {0.5, 0.0}}) {
            edge.engine.write(port(vtx_16), pack(x, y), all, edge.now);
            edge.engine.write(port(vtx_16), 0, all, edge.now);
        }
    edge.now += 1'000'000;
    edge.engine.run(edge.now);
    edge.begin(2);
    for (const auto& [x, y] : {std::pair{-0.5, 0.5}, {-0.5, -0.5}, {0.0, 0.5}, {0.0, -0.5}}) edge.vertex(x, y);
    check(edge.ram().vertices.size() == 6144 && edge.ram().polygons.size() == 1537 && !edge.engine.overflow(),
          "6140 + 3 + 1 sommets : le dernier triangle partage deux sommets et tient");
    edge.vertex(0.5, 0.5);
    check(edge.engine.overflow() && edge.ram().vertices.size() == 6144, "un de plus : débordement");
}

} // namespace

int main() {
    triangle_test();
    vertex_formats_test();
    culling_test();
    winding_test();
    strips_test();
    clipping_test();
    crossed_quad_test();
    viewport_test();
    viewport_rounding_test();
    one_dot_test();
    texture_coordinates_test();
    swap_and_overflow_test();
    return 0;
}
