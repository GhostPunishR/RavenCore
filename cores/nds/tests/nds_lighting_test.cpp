#include "ppu/geometry/geometry_engine.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>

// Éclairage, d'après GBATEK (« DS 3D Polygon Light Parameters ») : la couleur
// que NORMAL donne au sommet, lue dans la RAM des polygones (6 bits par
// composante : X × 2 + (X + 31) / 32 depuis 5 bits).
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::geometry;
using ravenemu::testing::check;

constexpr std::uint32_t all = 0xffff'ffffU;
constexpr std::uint32_t port(unsigned command) { return command * 4U; }
constexpr unsigned mtx_mode = 0x10, mtx_mult_3x3 = 0x1a, normal = 0x21, texcoord = 0x22, vtx_16 = 0x23,
                   polygon_attr = 0x29, teximage_param = 0x2a, dif_amb = 0x30, spe_emi = 0x31, light_vector = 0x32,
                   light_color = 0x33, shininess = 0x34, begin_vtxs = 0x40;
constexpr std::uint32_t white = 0x7fff;

// Vecteur de 3 × 10 bits, 9 bits de fraction (0,998 au plus).
constexpr std::uint32_t vector(double x, double y, double z) {
    const auto part = [](double value) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(value * 512)) & 0x3ffU; };
    return part(x) | (part(y) << 10U) | (part(z) << 20U);
}
constexpr double near_one = 511.0 / 512;
constexpr std::uint32_t rgb(unsigned r, unsigned g, unsigned b) { return r | (g << 5U) | (b << 10U); }
constexpr std::array<std::uint8_t, 3> six(unsigned r, unsigned g, unsigned b) {
    const auto expand = [](unsigned c) { return static_cast<std::uint8_t>(c * 2 + (c + 31) / 32); };
    return {expand(r), expand(g), expand(b)};
}

struct Bench {
    GeometryEngine engine;
    Cycles now{};

    void send(unsigned command, std::initializer_list<std::uint32_t> parameters = {0}) {
        for (const auto parameter : parameters) engine.write(port(command), parameter, all, now);
        now += 1000;
        engine.run(now);
    }
    // POLYGON_ATTR (lumières en bits 0-3), BEGIN_VTXS, NORMAL et un triangle :
    // la couleur du premier sommet.
    std::array<std::uint8_t, 3> lit(unsigned lights, std::uint32_t normal_vector) {
        send(polygon_attr, {0xc0U | (31U << 16U) | lights});
        send(begin_vtxs, {0});
        send(normal, {normal_vector});
        for (const auto xy : {0U, 0x800U, 0x0800'0000U}) send(vtx_16, {xy, 0});
        const auto& ram = engine.polygons().building();
        check(!ram.polygons.empty(), "triangle gardé");
        return ram.vertices[ram.polygons.back().vertices[0]].color;
    }
};

void emission_ambient_test() {
    Bench bench;
    bench.send(spe_emi, {rgb(5, 10, 15) << 16U});
    check(bench.lit(0, vector(0, 0, near_one)) == six(5, 10, 15), "sans lumière : l'émission seule");
    bench.send(light_color, {white});
    bench.send(dif_amb, {rgb(16, 8, 0) << 16U});
    bench.send(spe_emi, {0});
    check(bench.lit(1, vector(0, 0, near_one)) == six(16, 8, 0), "ambiant × couleur de la lumière (31 = 1,0)");
    bench.send(dif_amb, {rgb(31, 1, 0) << 16U});
    check(bench.lit(1, vector(0, 0, near_one)) == six(31, 1, 0), "ambiant et lumière à 31 : 31 (31 × 31 / 31)");
    check(bench.lit(0, vector(0, 0, near_one)) == six(0, 0, 0), "lumière coupée dans POLYGON_ATTR : rien");
    bench.send(spe_emi, {white << 16U});
    bench.send(dif_amb, {white << 16U});
    check(bench.lit(1, vector(0, 0, near_one)) == six(31, 31, 31), "somme bornée à 31");
    bench.send(dif_amb, {rgb(10, 20, 30) | 0x8000U});
    bench.send(begin_vtxs, {0});
    for (const auto xy : {0U, 0x800U, 0x0800'0000U}) bench.send(vtx_16, {xy, 0});
    const auto& ram = bench.engine.polygons().building();
    check(ram.vertices[ram.polygons.back().vertices[0]].color == six(10, 20, 30), "DIF_AMB bit 15 : couleur du sommet");
}

void diffuse_test() {
    Bench bench;
    bench.send(light_color, {white});
    bench.send(dif_amb, {white});
    bench.send(light_vector, {vector(0, 0, -near_one)});  // vers l'écran
    check(bench.engine.lighting().light_vector(0) == std::array<std::int32_t, 3>{0, 0, -4088}, "vecteur porté à 12 bits de fraction");
    check(bench.lit(1, vector(0, 0, near_one)) == six(31, 31, 31), "normale face à la lumière : diffus plein (0,996, arrondi)");
    check(bench.lit(1, vector(0, 0, 0.5)) == six(15, 15, 15), "normale de longueur 0,5 : diffus 0,499 × 31 = 15,5, arrondi à 15");
    check(bench.lit(1, vector(0, 0, -near_one)) == six(0, 0, 0), "normale dos à la lumière : rien (max(0, ...))");
    bench.send(light_color, {rgb(31, 0, 0) | (1U << 30U)});  // lumière 1 rouge, même direction
    bench.send(light_vector, {vector(0, 0, -near_one) | (1U << 30U)});
    bench.send(light_color, {rgb(0, 0, 0)});  // lumière 0 éteinte
    check(bench.lit(3, vector(0, 0, near_one)) == six(31, 0, 0), "deux lumières, chacune de sa couleur");
}

void directions_test() {
    Bench bench;
    bench.send(mtx_mode, {2});
    // Lignes (0, 0, -1), (0, 1, 0), (1, 0, 0) : x devient -z, -x devient z.
    bench.send(mtx_mult_3x3, {0, 0, std::uint32_t(-4096), 0, 4096, 0, 4096, 0, 0});
    bench.send(light_color, {white});
    bench.send(dif_amb, {white});
    bench.send(light_vector, {vector(near_one, 0, 0)});
    check(bench.engine.lighting().light_vector(0) == std::array<std::int32_t, 3>{0, 0, -4088} &&
              bench.engine.lighting().half_vector(0) == std::array<std::int32_t, 3>{0, 0, -4092},
          "LIGHT_VECTOR × matrice des directions ; H = (L + (0, 0, -1)) / 2");
    check(bench.lit(1, vector(-near_one, 0, 0)) == six(31, 31, 31), "NORMAL × matrice des directions");
}

void specular_test() {
    Bench bench;
    bench.send(light_color, {white});
    bench.send(light_vector, {vector(0, 0, -near_one)});
    bench.send(spe_emi, {white});  // spéculaire, sans table
    check(bench.lit(1, vector(0, 0, near_one)) == six(31, 31, 31), "brillance max(0, -H · N)² : 0,99 × 31, arrondi");
    // Normale de longueur 0,5 : -H · N = 0,4995, au carré 0,2495 → entrée 31
    // (992/4096) → 31 × 0,242 = 7,5, arrondi à 8.
    check(bench.lit(1, vector(0, 0, 0.5)) == six(8, 8, 8), "brillance : le niveau est mis au carré");
    std::initializer_list<std::uint32_t> table = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                                  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x8000'0000U};
    bench.send(shininess, table);  // entrée 127 : 0,5
    bench.send(spe_emi, {white | 0x8000U});
    check(bench.lit(1, vector(0, 0, near_one)) == six(16, 16, 16), "table de brillance : entrée 127 (0,5 × 31 = 15,5, arrondi à 16)");
}

void timing_and_texture_test() {
    Bench bench;
    const auto normal_time = [&](unsigned lights) {
        bench.send(polygon_attr, {lights});
        bench.send(begin_vtxs, {0});
        bench.engine.write(port(normal), 0, all, bench.now);
        Cycles cycles = 0;
        while ((bench.engine.read(0x200, bench.now + cycles) & 0x0800'0000U) != 0) ++cycles;
        bench.now += 1000;
        return cycles;
    };
    check(normal_time(0) == 9 && normal_time(1) == 9 && normal_time(3) == 10 && normal_time(7) == 11 && normal_time(15) == 12,
          "NORMAL : 9 cycles, un de plus par lumière au-delà de la première");
    bench.send(polygon_attr, {0xc0U | (31U << 16U)});
    bench.send(begin_vtxs, {0});
    bench.send(texcoord, {16U | (32U << 16U)});
    bench.send(normal, {vector(0.5, 0.25, 0)});  // mode 0 : la normale ne touche pas la texture
    for (const auto xy : {0U, 0x800U, 0x0800'0000U}) bench.send(vtx_16, {xy, 0});
    const auto& plain = bench.engine.polygons().building();
    check(plain.vertices[plain.polygons.back().vertices[0]].s == 16, "mode 0 : S et T de TEXCOORD");
    bench.send(teximage_param, {2U << 30U});  // mode 2 : au NORMAL
    bench.send(begin_vtxs, {0});
    bench.send(texcoord, {16U | (32U << 16U)});
    bench.send(normal, {vector(0.5, 0.25, 0)});
    for (const auto xy : {0U, 0x800U, 0x0800'0000U}) bench.send(vtx_16, {xy, 0});
    const auto& ram = bench.engine.polygons().building();
    check(!ram.polygons.empty(), "triangle gardé");
    const auto& vertex = ram.vertices[ram.polygons.back().vertices[0]];
    check(vertex.s == 16 + 8 && vertex.t == 32 + 4, "texture en mode 2 : (Nx, Ny, Nz) × matrice, plus S et T");
}

} // namespace

int main() {
    emission_ambient_test();
    diffuse_test();
    directions_test();
    specular_test();
    timing_and_texture_test();
    return 0;
}
