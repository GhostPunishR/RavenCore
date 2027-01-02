#include "ppu/raster/texture_decoder.hpp"

#include "check.hpp"
#include "gpu_lists.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <vector>

/** Textures : formats, bords, filtrage, niveaux de détail, cube et projection. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr Color black{0, 0, 0, 255}, white{255, 255, 255, 255}, red{255, 0, 0, 255}, green{0, 255, 0, 255};

void format_test() {
    const auto texel = [](TextureFormat format, std::initializer_list<std::uint8_t> values, std::size_t place = 0) {
        std::array<std::uint8_t, largest_tile> bytes{};
        std::copy(values.begin(), values.end(), bytes.begin());
        TexelTile texels{};
        decode_tile(format, bytes.data(), texels);
        return texels[place];
    };
    check(texel(TextureFormat::rgba8, {4, 3, 2, 1}) == Color{1, 2, 3, 4}, "RGBA8");
    check(texel(TextureFormat::rgb8, {3, 2, 1}) == Color{1, 2, 3, 255}, "RGB8");
    check(texel(TextureFormat::rgb5a1, {0x00, 0xf8}) == Color{255, 0, 0, 0} && texel(TextureFormat::rgb5a1, {0x3f, 0x00}) == Color{0, 0, 255, 255}, "RGB5A1");
    check(texel(TextureFormat::rgb565, {0xe0, 0x07}) == green && texel(TextureFormat::rgba4, {0x34, 0x12}) == Color{17, 34, 51, 68}, "RGB565 et RGBA4");
    check(texel(TextureFormat::la8, {7, 200}) == Color{200, 200, 200, 7} && texel(TextureFormat::hilo8, {7, 200}) == Color{200, 7, 0, 255}, "LA8 et HILO8");
    check(texel(TextureFormat::l8, {9}) == Color{9, 9, 9, 255} && texel(TextureFormat::a8, {9}) == Color{0, 0, 0, 9}, "L8 et A8");
    check(texel(TextureFormat::la4, {0x21}) == Color{34, 34, 34, 17}, "LA4");
    // Deux texels par octet, le premier dans les bits de poids faible.
    check(texel(TextureFormat::l4, {0x21}) == Color{17, 17, 17, 255} && texel(TextureFormat::l4, {0x21}, 1) == Color{34, 34, 34, 255}, "L4");
    check(texel(TextureFormat::a4, {0x21}, 1) == Color{0, 0, 0, 34}, "A4");
    // Ordre des texels : le troisième en mémoire est au-dessous du premier.
    check(texel(TextureFormat::l8, {0, 0, 9}, 8) == Color{9, 9, 9, 255}, "ordre d'un pavé");
}

void etc1_test() {
    const auto decoded = [](std::uint64_t block, bool alpha = false) {
        std::array<std::uint8_t, largest_tile> bytes{};
        if (alpha) bytes[0] = 0x21;  // alpha des deux premiers texels
        for (unsigned index = 0; index < 8; ++index) bytes[index + (alpha ? 8U : 0U)] = static_cast<std::uint8_t>(block >> (8U * index));
        TexelTile texels{};
        decode_tile(alpha ? TextureFormat::etc1a4 : TextureFormat::etc1, bytes.data(), texels);
        return texels;
    };
    // Mode séparé : rouge 8 et 4 sur quatre bits, tables 0 et 1, texel 0 au petit écart
    // positif, texel 1 (au-dessous) au grand écart négatif.
    const auto separate = decoded(0x84'00'00'04'0002'0002);
    check(separate[0] == Color{0x8a, 2, 2, 255} && separate[8] == Color{0x80, 0, 0, 255} && separate[2] == Color{0x49, 5, 5, 255}, "ETC1 séparé");
    // Mode proche, moitiés superposées : bleu 16, puis 16 - 3.
    const auto close = decoded(0x00'00'85'03'0000'0000);
    check(close[0] == Color{2, 2, 0x86, 255} && close[16] == Color{2, 2, 0x6d, 255} && close[3] == close[0], "ETC1 proche");
    check(decoded(0, true)[0].alpha == 17 && decoded(0, true)[8].alpha == 34 && decoded(0, true)[1].alpha == 0, "ETC1A4");
}

// Dessine un rectangle plein écran avec une texture L8, éventuellement ses niveaux.
struct Textured {
    Drawing drawing;
    CommandList list;

    Textured(std::uint32_t width, std::uint32_t height, std::uint32_t parameters) {
        list.write(reg::output_map + 1U, 0x1f10'0d0c);  // coordonnées s, t et profondeur
        list.write(reg::texture_config, 1).write(reg::texture_unit(0) + 1U, height | width << 16U);
        list.write(reg::texture_unit(0) + 2U, parameters).write(reg::texture_unit(0) + 4U, Drawing::texture_address >> 3U);
        list.write(reg::texture_type(0), 7);
        Drawing::combiner(list, 0, 0x0003'0003, 0, 0);
    }
    template <class Value>
    void texture(std::uint32_t address, std::uint32_t width, std::uint32_t height, Value&& value) {
        std::vector<std::uint8_t> texels(std::size_t{width} * height);
        for (std::uint32_t y = 0; y < height; ++y)
            for (std::uint32_t x = 0; x < width; ++x) texels[TiledLayout{width}.index(x, y)] = static_cast<std::uint8_t>(value(x, height - 1U - y));
        drawing.put(address, texels);
    }
    // Coordonnées aux coins, dans l'ordre d'une bande.
    void draw(std::array<std::array<float, 3>, 4> places) {
        std::array<PlainVertex, 4> corners{};
        for (std::uint32_t corner = 0; corner < 4; ++corner)
            corners[corner] = {{corner % 2U == 0 ? -1.0F : 1.0F, corner / 2U == 0 ? -1.0F : 1.0F, -0.5F, 1},
                               {places[corner][0], places[corner][1], places[corner][2], 0}};
        drawing.draw(corners, std::exchange(list, {}), 1);
    }
    void square(float low, float high) { draw({{{low, low, 1}, {high, low, 1}, {low, high, 1}, {high, high, 1}}}); }
    int light(std::uint32_t x, std::uint32_t y) { return drawing.pixel(x, y).red; }
};

void orientation_test() {
    Textured scene{64, 64, 0};
    scene.texture(Drawing::texture_address, 64, 64, [](auto x, auto y) { return x * 2 + (y >= 32 ? 128 : 0); });
    scene.square(0, 1);
    bool exact = true;
    for (std::uint32_t y = 0; y < 64; ++y)
        for (std::uint32_t x = 0; x < 64; ++x) exact = exact && scene.light(x, y) == static_cast<int>(x * 2 + (y >= 32 ? 128 : 0));
    check(exact, "un texel par pixel, la première ligne en haut");
    // Le programme change sa texture : l'image suivante la relit.
    scene.texture(Drawing::texture_address, 64, 64, [](auto, auto) { return 77; });
    scene.square(0, 1);
    check(scene.drawing.count({77, 77, 77, 255}) == 4096, "texture modifiée");
}

void uniform_tile_test() {
    // Un pavé d'une seule couleur à côté d'un pavé varié, à un texel par pixel puis agrandis :
    // le raccourci des pavés unis ne déborde pas sur son voisin.
    const auto value = [](std::uint32_t x, std::uint32_t y) { return x < 8 ? 90U : 100U + x + y; };
    Textured scene{64, 64, 0};
    scene.texture(Drawing::texture_address, 64, 64, value);
    scene.square(0, 1);
    bool exact = true;
    for (std::uint32_t y = 0; y < 64; ++y)
        for (std::uint32_t x = 0; x < 64; ++x) exact = exact && scene.light(x, y) == static_cast<int>(value(x, y));
    check(exact, "pavé uni à côté d'un pavé varié");
    // Filtrage entre deux pavés unis : seule leur limite se mélange.
    Textured smooth{16, 16, 2};
    smooth.texture(Drawing::texture_address, 16, 16, [](auto x, auto) { return x < 8 ? 0 : 200; });
    smooth.square(0, 1);
    check(smooth.light(29, 30) == 0 && smooth.light(34, 30) == 200 && smooth.light(31, 30) > 0 && smooth.light(32, 30) < 200,
          "filtrage entre deux pavés unis");
}

void wrap_test() {
    // Texture de 8 texels sur les coordonnées -1 à 3 : seize pixels par texture.
    const auto row = [](std::uint32_t wrap) {
        Textured scene{8, 8, wrap << 12U | wrap << 8U};
        scene.list.write(reg::texture_unit(0), 0xff00'00ff);
        scene.texture(Drawing::texture_address, 8, 8, [](auto x, auto) { return 10 + x * 10; });
        scene.draw({{{-1, 0, 1}, {3, 0, 1}, {-1, 1, 1}, {3, 1, 1}}});
        return std::array{scene.drawing.pixel(1, 9), scene.drawing.pixel(17, 9), scene.drawing.pixel(33, 9), scene.drawing.pixel(63, 9)};
    };
    const auto gray = [](std::uint8_t value) { return Color{value, value, value, 255}; };
    check(row(0) == std::array{gray(10), gray(10), gray(80), gray(80)}, "bord prolongé");
    check(row(1) == std::array{red, gray(10), red, red}, "couleur du bord");
    check(row(2) == std::array{gray(10), gray(10), gray(10), gray(80)}, "répétition");
    check(row(3) == std::array{gray(80), gray(10), gray(80), gray(80)}, "miroir");
}

void filter_test() {
    Textured scene{8, 8, 2};  // linéaire à l'agrandissement
    scene.texture(Drawing::texture_address, 8, 8, [](auto x, auto) { return x == 3 ? 200 : 0; });
    scene.square(0, 1);
    // Huit pixels par texel : le centre du texel 3 est entre les pixels 27 et 28.
    check(std::abs(scene.light(27, 30) - 188) <= 1 && std::abs(scene.light(28, 30) - 188) <= 1, "centre du texel");
    check(std::abs(scene.light(24, 30) - 112) <= 1 && std::abs(scene.light(20, 30) - 12) <= 1 && scene.light(19, 30) == 0, "dégradé entre deux texels");
}

void level_test() {
    // Niveaux de 32, 16 et 8 texels, chacun de sa couleur.
    const auto drawn = [](std::uint32_t parameters, float size, std::uint32_t lod) {
        Textured scene{32, 32, parameters};
        scene.list.write(reg::texture_unit(0) + 3U, lod);
        auto address = Drawing::texture_address;
        for (std::uint32_t level = 0, side = 32; level < 3; address += side * side, side /= 2U, ++level)
            scene.texture(address, side, side, [level](auto, auto) { return 50 + level * 50; });
        scene.square(0, size);
        return scene.light(30, 30);
    };
    constexpr std::uint32_t repeat = 2U << 12U | 2U << 8U, levels = 2U << 16U;
    check(drawn(repeat, 1, levels) == 50 && drawn(repeat, 4, levels) == 100 && drawn(repeat, 16, levels) == 150, "niveau choisi");
    check(drawn(repeat, 4, levels | 1U << 24U) == 100 && drawn(repeat, 1, levels | 1U << 24U) == 100, "premier niveau");
    check(drawn(repeat, 4, levels | 0x100) == 150, "décalage du niveau");
    check(std::abs(drawn(repeat | 1U << 24U, 2.8284271F, levels) - 75) <= 1, "mélange de deux niveaux");
}

void cube_test() {
    // Six faces de gris différents ; la moitié haute de chacune est plus claire.
    const auto face = [](float x, float y, float z) {
        Textured scene{8, 8, 1U << 28U};
        for (std::uint32_t number = 0; number < 6; ++number) {
            const auto address = Drawing::texture_address + number * 64U;
            scene.texture(address, 8, 8, [number](auto, auto row) { return 20 + number * 40 + (row >= 4 ? 10 : 0); });
            if (number != 0) scene.list.write(reg::texture_unit(0) + 4U + number, address >> 3U & 0x3f'ffffU);
        }
        scene.draw({{{x, y, z}, {x, y, z}, {x, y, z}, {x, y, z}}});
        return scene.light(30, 30);
    };
    check(face(1, 0.5F, 0) == 30 && face(-2, -1, 0) == 60, "faces ±x");
    check(face(0, 1, -0.5F) == 110 && face(0, -1, -0.5F) == 140, "faces ±y");
    check(face(0.2F, 0.5F, 3) == 190 && face(0.2F, -0.5F, -3) == 220, "faces ±z");
}

void projection_test() {
    // Coordonnées divisées par la troisième, qui varie sur l'image.
    Textured scene{64, 64, 3U << 28U};
    scene.texture(Drawing::texture_address, 64, 64, [](auto x, auto) { return x * 2; });
    scene.draw({{{0, 0, 1}, {4, 0, 4}, {0, 1, 1}, {4, 4, 4}}});
    // À mi-chemin : s = 2, profondeur = 2,5.
    check(std::abs(scene.light(32, 1) - 102) <= 3, "texture projetée");
}

void several_units_test() {
    // Unités 1 et 2 multipliées ; l'unité 2 partage les coordonnées de l'unité 1.
    Drawing drawing;
    CommandList list;
    list.write(reg::output_map + 1U, 0x1f1f'0f0e).write(reg::texture_config, 6U | 1U << 13U);
    for (const std::uint32_t unit : {1U, 2U}) {
        std::array<std::uint8_t, 64> texels{};
        for (std::uint32_t place = 0; place < 64; ++place) texels[place] = unit == 1 ? 255 : place % 2U != 0 ? 255 : 0;
        const auto address = Drawing::texture_address + unit * 0x100U;
        drawing.put(address, texels);
        list.write(reg::texture_unit(unit) + 1U, 8U | 8U << 16U).write(reg::texture_unit(unit) + 4U, address >> 3U).write(reg::texture_type(unit), 7);
    }
    Drawing::combiner(list, 0, 0x0054'0054, 0, 0x0001'0001);
    const std::array corners{PlainVertex{{-1, -1, -0.5F, 1}, {0, 0, 0, 0}}, PlainVertex{{1, -1, -0.5F, 1}, {1, 0, 0, 0}},
                             PlainVertex{{-1, 1, -0.5F, 1}, {0, 1, 0, 0}}, PlainVertex{{1, 1, -0.5F, 1}, {1, 1, 0, 0}}};
    drawing.draw(corners, std::move(list), 1);
    check(drawing.pixel(3, 3) == black && drawing.pixel(9, 3) == white && drawing.count(white) == 2048, "deux textures");
}

} // namespace

int main() {
    format_test();
    etc1_test();
    orientation_test();
    uniform_tile_test();
    wrap_test();
    filter_test();
    level_test();
    cube_test();
    projection_test();
    several_units_test();
}
