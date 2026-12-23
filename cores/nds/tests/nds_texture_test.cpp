#include "ppu/geometry/polygon_ram.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/raster/texture_blend.hpp"
#include "ppu/raster/texture_row.hpp"
#include "ppu/raster/texture_sampler.hpp"
#include "ppu/vram.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>

// Textures 3D, d'après GBATEK (« DS Memory Control - VRAM », « DS 3D Texture
// Attributes », « DS 3D Texture Formats », « DS 3D Texture Blending ») :
// emplacements de VRAM, formats, bornage et répétition, mélange avec la
// couleur des sommets, et rendu d'un polygone texturé.
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;

using Color = std::array<std::uint8_t, 3>;

constexpr std::uint32_t format(unsigned value) { return value << 26U; }
constexpr std::uint32_t size(unsigned s, unsigned t) { return (s << 20U) | (t << 23U); }
constexpr std::uint32_t repeat_s = 1U << 16U;
constexpr std::uint32_t repeat_t = 1U << 17U;
constexpr std::uint32_t flip_s = 1U << 18U;
constexpr std::uint32_t color0_transparent = 1U << 29U;
constexpr std::int32_t texel(int value) { return value * 16 + 8; }  // centre du texel

// Banques A et B en textures (emplacements 0 et 1), C en emplacement 2, E en
// palettes (0 à 3).
Vram texture_vram() {
    Vram vram;
    vram.set_control(0, 0x83);
    vram.set_control(1, 0x8b);
    vram.set_control(2, 0x93);
    vram.set_control(4, 0x83);
    return vram;
}

void slots_test() {
    Vram vram;
    vram.set_control(0, 0x80);  // A au LCDC
    vram.write(Vram::lcdc, 0x10, 0x1234, 2);
    vram.set_control(0, 0x8b);  // A : textures, emplacement 1
    check(vram.read(Vram::texture, 0x2'0010, 2) == 0x1234 && vram.read(Vram::texture, 0x10, 2) == 0 &&
              vram.read(Vram::bg_a, 0x10, 2) == 0 && vram.read(Vram::lcdc, 0x10, 2) == 0,
          "MST 3 : la banque A en emplacement de texture OFS, hors du CPU");
    vram.set_control(3, 0x9b);  // D : emplacement 3
    vram.write(Vram::texture, 0x6'0000, 0xbeef, 2);
    vram.set_control(3, 0x80);
    check(vram.read(Vram::lcdc, 0x6'0000, 2) == 0xbeef, "MST 3 : la banque D en emplacement 3");
    vram.set_control(4, 0x9b);  // E : palettes 0 à 3, OFS ignoré
    vram.set_control(5, 0x93);  // F : OFS 2, emplacement 4
    vram.set_control(6, 0x9b);  // G : OFS 3, emplacement 5
    vram.write(Vram::texture_palette, 0xfffe, 0x1111, 2);
    vram.write(Vram::texture_palette, 0x1'0000, 0x2222, 2);
    vram.write(Vram::texture_palette, 0x1'4000, 0x3333, 2);
    for (unsigned bank = 4; bank < 7; ++bank) vram.set_control(bank, 0x80);
    // Au LCDC : E en 80000h, F en 90000h, G en 94000h.
    check(vram.read(Vram::lcdc, 0x8'fffe, 2) == 0x1111 && vram.read(Vram::lcdc, 0x9'0000, 2) == 0x2222 &&
              vram.read(Vram::lcdc, 0x9'4000, 2) == 0x3333,
          "palettes de textures : E en 0 à 3, F et G en 0, 1, 4 ou 5");
}

void formats_test() {
    auto vram = texture_vram();
    // Palette : couleurs 0 à 7 en 0x20 (PLTT_BASE 2), en 0x08 pour 4 couleurs (PLTT_BASE 1).
    const std::array<std::uint16_t, 8> palette{0x0000, 0x001f, 0x03e0, 0x7c00, 0x7fff, 0x0010, 0x0200, 0x4000};
    for (unsigned index = 0; index < palette.size(); ++index) {
        vram.write(Vram::texture_palette, 0x20 + index * 2, palette[index], 2);
        vram.write(Vram::texture_palette, 0x08 + index * 2, palette[index], 2);
    }
    const Color red{63, 0, 0};
    const Color green{0, 63, 0};
    const Color blue{0, 0, 63};
    // Direct : texel (3, 2) d'une texture de 8 × 8.
    vram.write(Vram::texture, (2 * 8 + 3) * 2, 0x801f, 2);
    vram.write(Vram::texture, (2 * 8 + 4) * 2, 0x001f, 2);
    const auto direct = sample_texture(vram, format(7), 0, texel(3), texel(2));
    check(direct.color == red && direct.alpha == 31 && sample_texture(vram, format(7), 0, texel(4), texel(2)).alpha == 0,
          "direct : BGR555, bit 15 pour l'alpha");
    // 256 couleurs, à 0x1000 (TEXIMAGE_PARAM 200h), texture de 16 × 8 : texel (1, 1) à l'octet 17.
    vram.write(Vram::texture, 0x1000 + 17, 2, 1);
    const auto wide = format(4) | size(1, 0) | 0x200;
    check(sample_texture(vram, wide, 2, texel(1), texel(1)).color == green && sample_texture(vram, wide, 2, texel(0), texel(0)).alpha == 31 &&
              sample_texture(vram, wide | color0_transparent, 2, texel(0), texel(0)).alpha == 0,
          "256 couleurs : un octet par texel, largeur de 8 << N, couleur 0 transparente au bit 29");
    vram.write(Vram::texture, 0x2000, 0x21, 1);  // 16 couleurs : texel 0 dans les bits bas
    check(sample_texture(vram, format(3) | 0x400, 2, texel(0), texel(0)).color == red &&
              sample_texture(vram, format(3) | 0x400, 2, texel(1), texel(0)).color == green,
          "16 couleurs : 4 bits par texel, le premier dans les bits bas");
    vram.write(Vram::texture, 0x3000, 0xe4, 1);  // 4 couleurs : 0, 1, 2, 3 ; palette par pas de 8
    check(sample_texture(vram, format(2) | 0x600, 1, texel(2), texel(0)).color == green &&
              sample_texture(vram, format(2) | 0x600, 1, texel(3), texel(0)).color == blue,
          "4 couleurs : 2 bits par texel, palette par pas de 8 octets");
    vram.write(Vram::texture, 0x4000, (5U << 5U) | 3U, 1);  // A3I5
    vram.write(Vram::texture, 0x4001, (17U << 3U) | 2U, 1);  // A5I3
    const auto a3i5 = sample_texture(vram, format(1) | 0x800, 2, texel(0), texel(0));
    const auto a5i3 = sample_texture(vram, format(6) | 0x800, 2, texel(1), texel(0));
    check(a3i5.color == blue && a3i5.alpha == 22 && a5i3.color == green && a5i3.alpha == 17,
          "A3I5 (alpha × 4 + alpha / 2) et A5I3");
}

void compressed_test() {
    auto vram = texture_vram();
    // Couleurs de la palette 0 : rouge, bleu (5 bits), puis 2 et 3.
    for (const auto& [index, color] : std::initializer_list<std::pair<unsigned, std::uint16_t>>{{0, 0x001f}, {1, 0x7c00}, {2, 0x03e0}, {3, 0x7fff}})
        vram.write(Vram::texture_palette, index * 2, color, 2);
    // Bloc 1 (texels 4 à 7, lignes 0 à 3) d'une texture de 8 × 8 : ligne 0 = 0, 1, 2, 3.
    vram.write(Vram::texture, 4, 0xe4, 4);
    const auto sample = [&](unsigned mode, int x) {
        vram.write(Vram::texture, 0x2'0002, mode << 14U, 2);  // emplacement 1 : moitié de l'adresse du bloc
        return sample_texture(vram, format(5), 0, texel(x), texel(0));
    };
    check(sample(0, 4).color == Color{63, 0, 0} && sample(0, 5).color == Color{0, 0, 63} && sample(0, 6).color == Color{0, 63, 0} &&
              sample(0, 7).alpha == 0,
          "compressé, mode 0 : couleurs 0 à 2, texel 3 transparent");
    check(sample(1, 6).color == Color{31, 0, 31} && sample(1, 7).alpha == 0, "mode 1 : (couleur 0 + couleur 1) / 2");
    check(sample(2, 7).color == Color{63, 63, 63} && sample(2, 7).alpha == 31, "mode 2 : quatre couleurs");
    vram.write(Vram::texture, 4, 0x0100, 4);  // ligne 1 du bloc : texel (4, 1) = 1
    check(sample_texture(vram, format(5), 0, texel(4), texel(1)).color == Color{0, 0, 63} &&
              sample_texture(vram, format(5), 0, texel(4), texel(0)).color == Color{63, 0, 0},
          "compressé : une ligne de 4 texels par octet");
    vram.write(Vram::texture, 4, 0xe4, 4);
    check(sample(3, 6).color == Color{39, 0, 23} && sample(3, 7).color == Color{23, 0, 39}, "mode 3 : (5 × c0 + 3 × c1) / 8 et (3 × c0 + 5 × c1) / 8");
    // Emplacement 2 : index dans la moitié haute de l'emplacement 1.
    vram.write(Vram::texture, 0x4'0000, 0x01, 4);    // texel (0, 0) : 1
    vram.write(Vram::texture, 0x3'0000, 0x0001, 2);  // décalage de 4 octets : la couleur 1 est l'entrée 3
    check(sample_texture(vram, format(5) | 0x8000, 0, texel(0), texel(0)).color == Color{63, 63, 63},
          "compressé en emplacement 2 : index à 10000h de plus, palette décalée de 4 octets");
}

void coordinates_test() {
    auto vram = texture_vram();
    for (unsigned x = 0; x < 8; ++x) vram.write(Vram::texture, x * 2, 0x8000U | x, 2);  // rouge = x
    const auto red = [&](std::uint32_t parameters, std::int32_t s) { return sample_texture(vram, format(7) | parameters, 0, s, texel(0)).color[0]; };
    check(red(0, texel(-3)) == 0 && red(0, texel(12)) == red(0, texel(7)) && red(0, 15) == 0 && red(0, 16) == 3,
          "bornage : texels du bord répétés ; 4 bits de fraction");
    check(red(repeat_s, texel(9)) == 3 && red(repeat_s, texel(-1)) == red(0, texel(7)), "répétition");
    check(red(repeat_s | flip_s, texel(9)) == red(0, texel(6)) && red(repeat_s | flip_s, texel(-1)) == 0 &&
              red(repeat_s | flip_s, texel(17)) == 3,
          "retournement une fois sur deux");
    check(red(flip_s, texel(9)) == red(0, texel(7)), "retournement sans répétition : bornage");
    for (unsigned x = 0; x < 16; ++x) vram.write(Vram::texture, 0x200 + x * 2, 0x8000U | x, 2);
    const auto wide = [&](std::int32_t s) { return sample_texture(vram, format(7) | size(1, 0) | 0x40 | repeat_s | flip_s, 0, s, texel(0)).color[0]; };
    check(wide(texel(17)) == 29 && wide(texel(9)) == 19, "retournement sur 16 texels : 16 à 31 vont de 15 à 0");
    // Bornage en T sur 8 lignes d'une texture de 16 × 8 : la ligne 9 donne la 7.
    vram.write(Vram::texture, 0x400 + 7 * 32, 0x801fU, 2);
    check(sample_texture(vram, format(7) | size(1, 0) | 0x80, 0, texel(0), texel(9)).color[0] == 63, "hauteur propre à T : 8 << N");
    check(sample_texture(vram, format(0), 0, 0, 0).color == Color{63, 63, 63} && sample_texture(vram, format(0), 0, 0, 0).alpha == 31,
          "format 0 : blanc opaque");
    for (unsigned y = 0; y < 8; ++y) vram.write(Vram::texture, 0x100 + y * 16, 0x8000U | (y << 5U), 2);
    const auto green = [&](std::uint32_t parameters, std::int32_t t) { return sample_texture(vram, format(7) | 0x20 | parameters, 0, texel(0), t).color[1]; };
    check(green(repeat_t, texel(10)) == 5 && green(0, texel(10)) == 15 && green(repeat_t | (1U << 19U), texel(10)) == 11,
          "direction T : répétition, bornage et retournement");
}

// Une ligne de texels (texture_row.hpp) : ceux que `sample_texture` lit un par
// un, dans tous les formats, que la texture tienne dans une banque ou non.
void rows_test() {
    std::uint32_t seed = 0x1234'5678U;
    const auto next = [&seed](std::uint32_t limit) {
        seed = seed * 1'664'525U + 1'013'904'223U;
        return (seed >> 8U) % limit;
    };
    Vram vram;
    for (unsigned bank = 0; bank < 7; ++bank) vram.set_control(bank, 0x80);
    for (std::uint32_t offset = 0; offset < 0x9'8000; offset += 2) vram.write(Vram::lcdc, offset, next(0x1'0000), 2);
    // B avant A : l'emplacement 1 ne suit pas le 0 ; C et D superposées en 2.
    for (const auto& [bank, control] : std::initializer_list<std::pair<unsigned, std::uint8_t>>{
             {0, 0x8b}, {1, 0x83}, {2, 0x93}, {3, 0x93}, {4, 0x83}, {5, 0x93}, {6, 0x80}})
        vram.set_control(bank, control);
    std::array<std::int32_t, render_width> s{};
    std::array<std::int32_t, render_width> t{};
    std::array<std::uint8_t, render_width> wanted{};
    TextureRow row;
    bool same = true;
    for (unsigned round = 0; round < 4000 && same; ++round) {
        const auto parameters = format(round % 8) | size(next(5), next(5)) | (next(16) << 16U) | (next(2) << 29U) | next(0x1'0000);
        const auto palette = next(0x1800);
        for (unsigned index = 0; index < render_width; ++index) {
            s[index] = static_cast<std::int32_t>(next(0x4000)) - 0x2000;
            t[index] = static_cast<std::int32_t>(next(0x4000)) - 0x2000;
            wanted[index] = static_cast<std::uint8_t>(next(4) != 0 ? 1 : 0);
        }
        const auto begin = next(render_width);
        const auto end = begin + next(render_width - begin + 1);
        row.select(vram, texture_view(parameters, palette));
        row.read(s, t, wanted, begin, end);
        for (auto index = begin; index < end; ++index) {
            if (wanted[index] == 0) continue;
            const auto expected = sample_texture(vram, parameters, palette, s[index], t[index]);
            same = same && expand_color(row.color[index]) == expected.color && row.alpha[index] == expected.alpha;
        }
    }
    check(same, "ligne de texels : les mêmes que lus un par un");
}

void blend_test() {
    const Texel white{{63, 63, 63}, 31};
    const Color vertex{40, 20, 0};
    check(modulation(white, vertex, 31).color == vertex && modulation(white, vertex, 31).alpha == 31 && modulation(white, vertex, 9).alpha == 9,
          "modulation par un texel blanc : la couleur et l'alpha du sommet");
    const auto half = modulation(Texel{{31, 63, 0}, 15}, Color{31, 31, 63}, 31);
    check(half.color == Color{15, 31, 0} && half.alpha == 15, "modulation : ((T + 1) × (V + 1) - 1) / 64, alpha compris");
    check(modulation(Texel{{63, 63, 63}, 0}, vertex, 31).alpha == 0, "modulation : texel transparent, point transparent");
    const Texel red{{63, 0, 0}, 15};
    check(decal(red, Color{0, 0, 63}, 20).color == Color{30, 0, 31} && decal(red, vertex, 20).alpha == 20,
          "décalque : (T × At + V × (63 - At)) / 64, alpha du sommet");
    check(decal(Texel{{63, 0, 0}, 0}, vertex, 31).color == vertex && decal(Texel{{63, 0, 0}, 31}, vertex, 31).color == Color{63, 0, 0},
          "décalque : V si At = 0, T si At = 31");
    const Color table{20, 63, 0};
    check(toon(Texel{{31, 63, 63}, 31}, table, 31, false).color == Color{10, 63, 0}, "toon : la modulation par la couleur de la table");
    check(toon(Texel{{31, 63, 63}, 31}, table, 31, true).color == Color{30, 63, 0}, "surbrillance : plus la couleur de la table, bornée à 63");
}

// Scène de rendu : un carré de 8 × 8 points en haut à gauche, texture
// appliquée texel pour point.
struct Scene {
    geometry::PolygonRam ram;
    RenderRegisters registers;
    Renderer renderer;
    Vram vram = texture_vram();

    Scene() { registers.write(0x354 - 0x320, 0x7fff, 0xffffU); }
    // `transposed` : s suit les lignes et t les colonnes.
    void square(std::uint32_t texture, std::uint32_t attributes, Color color = {63, 63, 63}, std::int32_t z = 0, std::uint32_t palette = 0,
                bool transposed = false) {
        geometry::Polygon polygon;
        polygon.attributes = attributes;
        polygon.texture = texture;
        polygon.palette = palette;
        for (const auto& [x, y] : std::initializer_list<std::pair<int, int>>{{0, 184}, {8, 184}, {8, 192}, {0, 192}}) {
            geometry::Vertex vertex;
            vertex.screen_x = x;
            vertex.screen_y = y;
            vertex.clip = {0, 0, z, 4096};
            vertex.color = color;
            vertex.s = static_cast<std::int16_t>(x * 16);
            vertex.t = static_cast<std::int16_t>((192 - y) * 16);
            if (transposed) std::swap(vertex.s, vertex.t);
            polygon.vertices[polygon.count++] = static_cast<std::uint16_t>(ram.vertices.size());
            ram.vertices.push_back(vertex);
        }
        ram.polygons.push_back(polygon);
    }
    void render(std::uint32_t display_control = 1) { renderer.render(ram, display_control, registers, vram); }
};

constexpr std::uint32_t opaque = 0xc0U | (31U << 16U);

void render_test() {
    Scene scene;
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 0; x < 8; ++x) scene.vram.write(Vram::texture, (y * 8 + x) * 2, 0x8000U | x | (y << 5U), 2);
    scene.square(format(7), opaque);
    scene.render();
    check(scene.renderer.pixel(3, 5).color == Color{7, 11, 0} && scene.renderer.pixel(7, 0).color == Color{15, 0, 0},
          "texture directe appliquée point pour texel, (0, 0) en haut à gauche");
    scene.render(0);
    check(scene.renderer.pixel(3, 5).color == Color{63, 63, 63}, "DISP3DCNT bit 0 à 0 : pas de texture");
    Scene turned;  // s constant le long d'une ligne, t variable : chaque point garde son texel
    turned.vram = scene.vram;
    turned.square(format(7), opaque, Color{63, 63, 63}, 0, 0, true);
    turned.render();
    check(turned.renderer.pixel(3, 5).color == Color{11, 7, 0} && turned.renderer.pixel(4, 5).color == Color{11, 9, 0},
          "texture tournée : t change le long de la ligne");

    Scene holes;  // texel transparent : rien n'est dessiné, sauf en décalque
    holes.vram.write(Vram::texture, 0, 0x001f, 2);
    holes.square(format(7), opaque);
    holes.render();
    check(holes.renderer.pixel(0, 0).alpha == 0 && holes.renderer.pixel(1, 0).alpha == 0, "texel d'alpha 0 : point non dessiné");
    Scene decal_scene;
    decal_scene.square(format(7), opaque | 0x10U, Color{0, 0, 63});
    decal_scene.render();
    check(decal_scene.renderer.pixel(0, 0).color == Color{0, 0, 63} && decal_scene.renderer.pixel(0, 0).alpha == 31,
          "décalque d'un texel transparent : la couleur du sommet");

    Scene toon_scene;  // sans texture : la couleur de la table, indexée par le rouge du sommet
    toon_scene.registers.write(0x388 - 0x320, 0x03e0U << 16U, 0xffff'0000U);  // couleur 5 (mot 388h, moitié haute) : vert
    toon_scene.square(0, opaque | 0x20U, Color{11, 0, 0});
    toon_scene.render(0);
    check(toon_scene.renderer.pixel(2, 2).color == Color{0, 63, 0}, "toon sans texture : TOON_TABLE[Rv / 2]");
    toon_scene.render(2);  // surbrillance : la couleur de la table, ajoutée à elle-même
    check(toon_scene.renderer.pixel(2, 2).color == Color{0, 63, 0}, "surbrillance sans texture, bornée à 63");
    toon_scene.registers.write(0x388 - 0x320, 0x0140U << 16U, 0xffff'0000U);  // couleur 5 : vert 10 (6 bits : 21)
    toon_scene.render(2);
    check(toon_scene.renderer.pixel(2, 2).color == Color{0, 42, 0}, "surbrillance : 21 + 21");
    Scene plain_decal;  // décalque sans texture : la couleur du sommet
    plain_decal.square(format(7), opaque | 0x10U, Color{0, 0, 63});
    plain_decal.render(0);
    check(plain_decal.renderer.pixel(0, 0).color == Color{0, 0, 63}, "décalque sans texture : la couleur du sommet");
}

void translucent_texture_test() {
    // A5I3 d'alpha 15 posé avant un carré opaque plus loin : tracé après lui, et mêlé.
    Scene scene;
    scene.vram.write(Vram::texture_palette, 2, 0x001f, 2);
    for (unsigned index = 0; index < 64; ++index) scene.vram.write(Vram::texture, index, (15U << 3U) | 1U, 1);
    scene.square(format(6), opaque, Color{63, 63, 63}, -2048);
    scene.square(0, opaque, Color{0, 0, 63}, 0);
    scene.render(1 | 8);
    check(scene.renderer.pixel(4, 4).color == Color{31, 0, 31} && scene.renderer.pixel(4, 4).alpha == 31,
          "texture A5I3 : polygone tracé avec les translucides, mêlé au point du dessous");
    Scene a3i5;  // A3I5 aussi, tracé après le carré opaque plus loin
    a3i5.vram.write(Vram::texture_palette, 2, 0x001f, 2);
    for (unsigned index = 0; index < 64; ++index) a3i5.vram.write(Vram::texture, index, (3U << 5U) | 1U, 1);
    a3i5.square(format(1), opaque, Color{63, 63, 63}, -2048);
    a3i5.square(0, opaque, Color{0, 0, 63}, 0);
    a3i5.render(1 | 8);
    check(a3i5.renderer.pixel(4, 4).color[2] != 63 && a3i5.renderer.pixel(4, 4).color[0] != 0, "texture A3I5 : tracée avec les translucides");
    Scene off;  // textures coupées : le polygone A5I3 est opaque, tracé dans l'ordre de la RAM
    off.square(format(6), opaque, Color{63, 63, 63});
    off.square(0, opaque, Color{0, 0, 63});
    off.render(0);
    check(off.renderer.pixel(4, 4).color == Color{63, 63, 63}, "sans textures : A5I3 ne rend pas le polygone translucide");
    Scene depth;  // un point translucide n'écrit pas la profondeur sans le bit 11
    for (unsigned index = 0; index < 64; ++index) depth.vram.write(Vram::texture, index, (15U << 3U) | 1U, 1);
    depth.square(format(6), opaque, Color{63, 63, 63}, -2048);
    depth.square(0, 0xc0U | (20U << 16U) | (1U << 24U), Color{0, 63, 0}, 0);  // autre identifiant
    depth.render(1 | 8);
    check(depth.renderer.pixel(4, 4).color[1] != 0, "point translucide d'un polygone d'alpha 31 : profondeur gardée");
    Scene test;  // test alpha sur l'alpha du point après la texture
    for (unsigned index = 0; index < 64; ++index) test.vram.write(Vram::texture, index, (15U << 3U) | 1U, 1);
    test.registers.write(0x340 - 0x320, 15, 0xffU);
    test.square(format(6), opaque);
    test.render(1 | 4);
    check(test.renderer.pixel(4, 4).alpha == 0, "test alpha : 15 ≤ ALPHA_TEST_REF 15, point non dessiné");
    test.registers.write(0x340 - 0x320, 14, 0xffU);
    test.render(1 | 4);
    check(test.renderer.pixel(4, 4).alpha == 15, "test alpha : 15 > 14, point dessiné");
}

} // namespace

int main() {
    slots_test();
    formats_test();
    compressed_test();
    coordinates_test();
    rows_test();
    blend_test();
    render_test();
    translucent_texture_test();
    return 0;
}
