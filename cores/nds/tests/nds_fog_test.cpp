#include "ppu/raster/fog.hpp"
#include "render_scene.hpp"

#include "check.hpp"

#include <cstdint>

// Brouillard, d'après GBATEK (« FOG_COLOR », « FOG_OFFSET », « FOG_TABLE »).
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t fog_on = 0x80;
constexpr std::uint32_t fog_bit = 0x8000;

void table(RenderRegisters& registers, std::initializer_list<std::pair<unsigned, unsigned>> densities) {
    for (const auto& [index, density] : densities)
        registers.write(0x360 - 0x320 + (index / 4) * 4, density << ((index & 3U) * 8U), 0xffU << ((index & 3U) * 8U));
}

std::uint32_t depth(std::uint32_t value) { return value << 9U; }  // 15 bits vers 24

void density_test() {
    RenderRegisters registers;
    registers.write(0x35c - 0x320, 0x100, 0xffffU);  // FOG_OFFSET : bornes en 500h, 900h, D00h…
    table(registers, {{0, 6}, {1, 64 | 0x80}, {2, 127}, {30, 10}, {31, 100}});  // bit 7 inutilisé
    check(fog_density(registers, 0, depth(0)) == 6 && fog_density(registers, 0, depth(0x4ff)) == 6 && fog_density(registers, 0, depth(0x500)) == 6,
          "densité 0 avant la première borne et sur elle");
    check(fog_density(registers, 0, depth(0x700)) == 35 && fog_density(registers, 0, depth(0x900)) == 64,
          "interpolée entre deux bornes (7 bits), exacte sur la borne");
    check(fog_density(registers, 0, depth(0xd00)) == 128, "densité 127 traitée comme 128");
    // FOG_SHIFT 1 : pas de 200h, dernière borne en 100h + 200h × 32 = 4100h.
    check(fog_density(registers, 0x100, depth(0x3f00)) == 10 && fog_density(registers, 0x100, depth(0x40ff)) == 99 &&
              fog_density(registers, 0x100, depth(0x4100)) == 100,
          "densité 31 au-delà de la dernière borne");
    check(fog_density(registers, 0xb00, depth(0xff)) == 6 && fog_density(registers, 0xb00, depth(0x100)) == 100,
          "FOG_SHIFT 11 : pas nul, densités 0 et 31 seulement");
}

// Plan arrière noir opaque, brouillard bleu d'alpha 31, densité 64 partout.
RenderScene foggy() {
    RenderScene scene;
    scene.registers.write(0x350 - 0x320, 31U << 16U, 0xffff'ffffU);
    scene.registers.write(0x358 - 0x320, 0x7c00U | (31U << 16U), 0xffff'ffffU);
    for (unsigned index = 0; index < 32; ++index) table(scene.registers, {{index, 64}});
    return scene;
}

void blend_test() {
    auto scene = foggy();
    scene.rectangle(0, 0, 20, 20, opaque_attributes(1) | fog_bit);
    scene.rectangle(30, 0, 50, 20, opaque_attributes(1));
    scene.render(fog_on);
    check(scene.at(5, 185).color == Color{31, 31, 63} && scene.at(5, 185).alpha == 31, "point opaque au drapeau de brouillard : mêlé à moitié");
    check(scene.at(35, 185).color == Color{63, 63, 63} && scene.at(100, 100).color == Color{0, 0, 0},
          "sans le drapeau, ni le polygone ni le plan arrière");
    scene.render(0);
    check(scene.at(5, 185).color == Color{63, 63, 63}, "DISP3DCNT bit 7 à 0 : pas de brouillard");
    scene.registers.write(0x350 - 0x320, fog_bit, fog_bit);
    scene.render(fog_on);
    check(scene.at(100, 100).color == Color{0, 0, 31}, "plan arrière : CLEAR_COLOR bit 15");
    scene.registers.write(0x350 - 0x320, 0, fog_bit);
    scene.vram.set_control(2, 0x93);
    scene.vram.set_control(3, 0x9b);
    scene.vram.write(Vram::texture, 0x4'0000U + (100 * 256 + 100) * 2, 0x8000, 2);           // noir opaque
    scene.vram.write(Vram::texture, 0x6'0000U + (100 * 256 + 100) * 2, 0x8000 | 0x7fff, 2);  // brouillard
    scene.vram.write(Vram::texture, 0x4'0000U + (100 * 256 + 101) * 2, 0x8000, 2);
    scene.vram.write(Vram::texture, 0x6'0000U + (100 * 256 + 101) * 2, 0x7fff, 2);
    scene.render(fog_on | 0x4000);
    check(scene.at(100, 100).color == Color{0, 0, 31} && scene.at(101, 100).color == Color{0, 0, 0},
          "plan arrière en bitmap : bit 15 de la profondeur");

    auto alpha = foggy();  // alpha seul, brouillard d'alpha 0
    alpha.registers.write(0x358 - 0x320, 0x7c00U, 0xffff'ffffU);
    alpha.rectangle(0, 0, 20, 20, opaque_attributes(1) | fog_bit);                                    // profondeur 4000h
    alpha.rectangle(30, 0, 50, 20, opaque_attributes(1) | fog_bit, Color{63, 63, 63}, -4096);        // profondeur 0
    alpha.render(fog_on | 0x40);
    check(alpha.at(5, 185).color == Color{63, 63, 63} && alpha.at(5, 185).alpha == 15, "DISP3DCNT bit 6 : l'alpha seul");
    check(alpha.at(35, 185).alpha == 31, "avant la première borne, l'alpha du brouillard vaut 31");
}

void flag_test() {
    auto scene = foggy();  // translucide sans brouillard sur un point qui en a : ET logique
    scene.rectangle(0, 0, 20, 20, opaque_attributes(1) | fog_bit);
    scene.rectangle(0, 0, 20, 20, 0xc0U | (15U << 16U), Color{63, 63, 63}, -2048);
    scene.rectangle(30, 0, 50, 20, opaque_attributes(1) | fog_bit);
    scene.rectangle(30, 0, 50, 20, 0xc0U | (15U << 16U) | fog_bit, Color{63, 63, 63}, -2048);
    scene.render(fog_on | 8);
    check(scene.at(5, 185).color == Color{63, 63, 63} && scene.at(35, 185).color[0] != 63,
          "point translucide : drapeau du tampon ET POLYGON_ATTR bit 15");
    auto plain = foggy();  // translucide avec brouillard sur un point qui n'en a pas : pas de brouillard
    plain.rectangle(0, 0, 20, 20, opaque_attributes(1));
    plain.rectangle(0, 0, 20, 20, 0xc0U | (15U << 16U) | fog_bit, Color{63, 63, 63}, -2048);
    plain.render(fog_on | 8);
    check(plain.at(5, 185).color == Color{63, 63, 63}, "point translucide sur un point sans brouillard : pas de brouillard");
    auto opaque = foggy();  // opaque sans brouillard sur un point qui en a : remplacé
    opaque.registers.write(0x350 - 0x320, fog_bit, fog_bit);
    opaque.rectangle(0, 0, 20, 20, opaque_attributes(1));
    opaque.render(fog_on);
    check(opaque.at(5, 185).color == Color{63, 63, 63}, "point opaque : le drapeau remplacé par POLYGON_ATTR bit 15");
    auto edges = foggy();  // contours puis brouillard
    edges.registers.write(0x330 - 0x320, 0x001fU, 0xffffU);
    edges.rectangle(10, 10, 20, 20, opaque_attributes(1) | fog_bit);
    edges.render(fog_on | 0x20);
    check(edges.at(10, 176).color == Color{31, 0, 31}, "le brouillard s'applique après les contours");
}

} // namespace

int main() {
    density_test();
    blend_test();
    flag_test();
    return 0;
}
