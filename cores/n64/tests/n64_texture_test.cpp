#include "check.hpp"
#include "display_list.hpp"

#include <exception>
#include <iostream>
#include <string>

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

namespace {

constexpr rdp::Word plain = rdp::no_dither | rdp::color_texture;
// L'alpha du texel, montré comme une couleur.
constexpr rdp::Word show_alpha = rdp::combine({.a = rdp::one, .c = rdp::texel0_alpha});

// Charge `texels` points d'une image par ligne unique, au début de la TMEM.
void load_row(Canvas& canvas, TexelFormat format, TexelSize size, unsigned texels, rdp::TileAxisSetup s = {}, unsigned palette = 0) {
    // Quatre bits par point : chargés comme des octets, deux par deux.
    const bool nibbles = size == TexelSize::bits4;
    const TexelSize loaded = nibbles ? TexelSize::bits8 : size;
    const unsigned count = nibbles ? texels / 2U : texels;
    canvas.run({rdp::texture_image(format, loaded, count, Canvas::texture), rdp::tile(format, loaded, 1, 0, 7), rdp::load_block(count, 0, 7),
                rdp::tile(format, size, 1, 0, 0, palette, s), rdp::tile_size(0, 0, (texels - 1U) * 4U, 0)});
}

// Dessine la ligne, un texel par point, à partir du texel `first`.
void draw_row(Canvas& canvas, rdp::Word modes, rdp::Word combine, double first = 0, unsigned points = 8) {
    canvas.run({rdp::modes(modes), combine});
    canvas.run(rdp::textured_rectangle(0, 0, points * 4U, 4, first, 0, 1, 0));
}

struct FormatCase {
    const char* name;
    TexelFormat format;
    TexelSize size;
    std::initializer_list<std::uint8_t> bytes;
    std::uint32_t color[2];
    std::uint32_t alpha[2];
};

void every_format_unpacks() {
    const FormatCase cases[] = {
        {"RGBA16", TexelFormat::rgba, TexelSize::bits16, {0x08, 0xBE, 0xF8, 0x01}, {0x0810FF, 0xFF0000}, {0x000000, 0xFFFFFF}},
        {"RGBA32", TexelFormat::rgba, TexelSize::bits32, {1, 2, 3, 4, 5, 6, 7, 8}, {0x010203, 0x050607}, {0x040404, 0x080808}},
        {"IA16", TexelFormat::intensity_alpha, TexelSize::bits16, {0x7F, 0x20, 0x01, 0xFE}, {0x7F7F7F, 0x010101}, {0x202020, 0xFEFEFE}},
        {"IA8", TexelFormat::intensity_alpha, TexelSize::bits8, {0xA5, 0x0F}, {0xAAAAAA, 0x000000}, {0x555555, 0xFFFFFF}},
        {"IA4", TexelFormat::intensity_alpha, TexelSize::bits4, {0x6F}, {0x6D6D6D, 0xFFFFFF}, {0x000000, 0xFFFFFF}},
        {"I8", TexelFormat::intensity, TexelSize::bits8, {0x12, 0xFE}, {0x121212, 0xFEFEFE}, {0x121212, 0xFEFEFE}},
        {"I4", TexelFormat::intensity, TexelSize::bits4, {0x93}, {0x999999, 0x333333}, {0x999999, 0x333333}},
    };
    for (const auto& it : cases) {
        for (const bool alpha : {false, true}) {
            Canvas canvas;
            canvas.put(0, it.bytes);
            load_row(canvas, it.format, it.size, 8);
            draw_row(canvas, plain, alpha ? show_alpha : rdp::show(rdp::texel0), 0, 2);
            const auto& expected = alpha ? it.alpha : it.color;
            check(canvas.color(0, 0) == expected[0] && canvas.color(1, 0) == expected[1], std::string{it.name} + (alpha ? ", alpha" : ", couleur"));
        }
    }
}

void palettes_give_the_colors() {
    Canvas canvas;
    canvas.put(0, {0x21, 0x00, 0x00, 0x00});                  // couleurs 2 puis 1
    canvas.put(0x40, {0x00, 0x00, 0xF8, 0x01, 0x07, 0xC0});   // noir, rouge opaque, vert transparent
    // La palette numéro 3 commence à la couleur 48, dans la seconde moitié de la TMEM.
    canvas.run({rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 1, Canvas::texture + 0x40),
                rdp::tile(TexelFormat::rgba, TexelSize::bits4, 0, 0x800 + 48 * 8, 6), rdp::load_palette(0, 15, 6)});
    load_row(canvas, TexelFormat::indexed, TexelSize::bits4, 8, {}, 3);
    draw_row(canvas, plain | rdp::palette, rdp::show(rdp::texel0), 0, 3);
    check(canvas.color(0, 0) == 0x00FF00 && canvas.color(1, 0) == 0xFF0000 && canvas.color(2, 0) == 0, "palette RGBA16");
    draw_row(canvas, plain | rdp::palette, show_alpha, 0, 2);
    check(canvas.color(0, 0) == 0 && canvas.color(1, 0) == 0xFFFFFF, "alpha de la palette");
    draw_row(canvas, plain | rdp::intensity_palette, rdp::show(rdp::texel0), 0, 2);
    check(canvas.color(0, 0) == 0x070707 && canvas.color(1, 0) == 0xF8F8F8, "palette IA16");
    draw_row(canvas, plain, rdp::show(rdp::texel0), 0, 2);
    check(canvas.color(0, 0) == 0x323232 && canvas.color(1, 0) == 0x313131, "sans palette, le numéro lui-même");

    // Une image à 32 bits donne une couleur par mot de 64 bits, et un descripteur
    // à 8 bits les range à la suite.
    canvas.put(0x80, {0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0xC0});
    canvas.run({rdp::texture_image(TexelFormat::rgba, TexelSize::bits32, 1, Canvas::texture + 0x80),
                rdp::tile(TexelFormat::rgba, TexelSize::bits8, 0, 0x800 + 49 * 8, 6), rdp::load_palette(0, 3, 6)});
    draw_row(canvas, plain | rdp::palette, rdp::show(rdp::texel0), 0, 2);
    check(canvas.color(0, 0) == 0x00FF00 && canvas.color(1, 0) == 0, "palette prise dans une image à 32 bits");
}

// Une image de 8 sur 2 en I8, dont chaque octet vaut son rang. Les deux
// chargements rangent la ligne impaire de la même façon.
void loads_agree_on_lines() {
    for (const bool block : {false, true}) {
        Canvas canvas;
        for (std::uint32_t at = 0; at < 16; ++at) canvas.ram.write<std::uint8_t>(Canvas::texture + at, static_cast<std::uint8_t>(0x10 + at));
        // En bloc, les mots se suivent déjà : le descripteur du chargement a des
        // lignes de zéro mot.
        canvas.run({rdp::texture_image(TexelFormat::intensity, TexelSize::bits8, 8, Canvas::texture),
                    rdp::tile(TexelFormat::intensity, TexelSize::bits8, block ? 0 : 1, 0, 7), block ? rdp::load_block(16, 0x800, 7) : rdp::load_tile(0, 0, 28, 4, 7),
                    rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, 0), rdp::tile_size(0, 0, 28, 4), rdp::modes(plain), rdp::show(rdp::texel0)});
        canvas.run(rdp::textured_rectangle(0, 0, 32, 8, 0, 0, 1, 1));
        check(canvas.color(0, 0) == 0x101010 && canvas.color(7, 0) == 0x171717, "première ligne");
        check(canvas.color(0, 1) == 0x181818 && canvas.color(5, 1) == 0x1D1D1D, "ligne impaire");
        // Retourné, s suit les lignes et t les points.
        canvas.run(rdp::textured_rectangle(0, 0, 8, 32, 0, 0, 1, 1, 0, true));
        check(canvas.color(0, 3) == 0x131313 && canvas.color(1, 3) == 0x1B1B1B, "rectangle retourné");
        canvas.run({rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, 0, 0, 0, {}, {.mask = 1})});
        canvas.run(rdp::textured_rectangle(0, 0, 4, 12, 0, 1, 1, 1));
        check(canvas.color(0, 0) == 0x181818 && canvas.color(0, 1) == 0x101010 && canvas.color(0, 2) == 0x181818, "les lignes se répètent à part");
    }
    // Une partie seulement de l'image.
    Canvas part;
    for (std::uint32_t at = 0; at < 64; ++at) part.ram.write<std::uint8_t>(Canvas::texture + at, static_cast<std::uint8_t>(at));
    part.run({rdp::texture_image(TexelFormat::intensity, TexelSize::bits8, 16, Canvas::texture), rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, 0),
              rdp::load_tile(8, 4, 16, 8), rdp::modes(plain), rdp::show(rdp::texel0)});
    part.run(rdp::textured_rectangle(0, 0, 8, 8, 2, 1, 1, 1));
    check(part.color(0, 0) == 0x121212 && part.color(1, 1) == 0x232323, "les coordonnées partent du coin chargé");
}

void coordinates_wrap_as_asked() {
    const auto row = [](rdp::TileAxisSetup axis, double first, unsigned last = 7) {
        Canvas canvas;
        canvas.put(0, {0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18}); // jamais zéro, comme le reste de la TMEM
        load_row(canvas, TexelFormat::intensity, TexelSize::bits8, 8, axis);
        canvas.run({rdp::tile_size(0, 0, last * 4U, 0)});
        draw_row(canvas, plain, rdp::show(rdp::texel0), first, 16);
        std::string digits;
        for (std::uint32_t x = 0; x < 16; ++x) digits += static_cast<char>('0' - 1 + static_cast<int>(canvas.color(x, 0) & 0xFU));
        return digits;
    };
    check(row({.mask = 2}, 0) == "0123012301230123", "répétition");
    check(row({.mask = 2, .mirror = true}, 0) == "0123321001233210", "miroir");
    check(row({.mask = 2, .mirror = true}, -2) == "1001233210012332", "avant l'origine aussi");
    check(row({.mask = 0}, -2) == "0001234567777777", "sans masque, toujours borné");
    check(row({.mask = 2, .clamp = true}, 0, 5) == "0123011111111111", "borné après la répétition");
    check(row({.mask = 3, .shift = 1}, 0) == "0011223344556677", "coordonnées divisées par deux");
    check(row({.mask = 3, .shift = 15}, 0) == "0246024602460246", "multipliées par deux");
    check(row({.mask = 3, .clamp = true}, 0, 5) == "0123455555555555", "dernier point de la zone");
}

void filter_uses_three_points() {
    Canvas canvas;
    // 0, 64 au-dessus ; 128, 255 au-dessous.
    canvas.put(0, {0, 64});
    canvas.put(8, {128, 255});
    canvas.run({rdp::texture_image(TexelFormat::intensity, TexelSize::bits8, 8, Canvas::texture), rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, 0),
                rdp::load_tile(0, 0, 28, 4), rdp::modes(plain | rdp::filtered), rdp::show(rdp::texel0)});
    const auto at = [&canvas](double s, double t) {
        canvas.run(rdp::textured_rectangle(0, 0, 4, 4, s, t, 0, 0));
        return canvas.color(0, 0) & 0xFFU;
    };
    check(at(0, 0) == 0 && at(1, 1) == 255, "sur un point, ce point");
    check(at(0.25, 0.25) == 48, "triangle du haut");      // 0 + 64 / 4 + 128 / 4
    check(at(0.75, 0.75) == 176, "triangle du bas");      // 255 - 191 / 4 - 127 / 4 = 175,5, arrondi vers le haut
    check(at(0.5, 0.5) == 96, "au milieu, trois points"); // 255 - 191 / 2 - 127 / 2
    canvas.run({rdp::modes(plain | rdp::filtered | rdp::middle_average)});
    check(at(0.5, 0.5) == 112, "ou les quatre, dans ce mode"); // (0 + 64 + 128 + 255 + 2) / 4
    canvas.run({rdp::modes(plain)});
    check(at(0.75, 0.75) == 0, "sans filtre, le point du coin");
}

[[nodiscard]] Primitive textured_triangle(double s, double s_across, double w) {
    Primitive it;
    it.middle = it.bottom = 16;
    it.major = {0, 0};
    it.upper = it.lower = {rdp::fixed(8), 0};
    it.textured = true;
    it.texture[0] = {rdp::fixed(s * 32), rdp::fixed(s_across * 32), 0, 0};
    it.texture[2] = {rdp::fixed(w), 0, 0, 0};
    return it;
}

void perspective_divides_coordinates() {
    Canvas canvas;
    canvas.put(0, {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17});
    load_row(canvas, TexelFormat::intensity, TexelSize::bits8, 8);
    canvas.run({rdp::modes(plain | rdp::perspective), rdp::show(rdp::texel0)});
    canvas.run(rdp::triangle(textured_triangle(0, 1, 0x4000)));
    check(canvas.color(1, 0) == 0x121212 && canvas.color(3, 0) == 0x161616, "une profondeur de moitié double les coordonnées");
    canvas.run(rdp::triangle(textured_triangle(1, 0, -1)));
    check(canvas.color(0, 0) == 0x171717, "profondeur négative : tout au bout");
    // Entre deux points de la table d'inverses : 128 texels par 2^14 / 0x4080,
    // soit le texel 254.
    load_row(canvas, TexelFormat::intensity, TexelSize::bits8, 8, {.mask = 3});
    canvas.run(rdp::triangle(textured_triangle(128, 0, 0x4080)));
    check(canvas.color(0, 0) == 0x161616, "l'inverse est interpolé");
    canvas.run({rdp::modes(plain)});
    canvas.run(rdp::triangle(textured_triangle(0, 1, 0x4000)));
    check(canvas.color(1, 0) == 0x111111, "sans perspective, telles quelles");
}

void distance_selects_a_level() {
    Canvas canvas;
    canvas.put(0, {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33});
    canvas.run({rdp::texture_image(TexelFormat::intensity, TexelSize::bits8, 24, Canvas::texture), rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, 0, 7),
                rdp::load_block(24, 0, 7)});
    for (unsigned level = 0; level < 3; ++level) {
        canvas.run({rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, level * 8U, level, 0, {.mask = 3, .shift = level}), rdp::tile_size(0, 0, 28, 0, level)});
    }
    canvas.run({rdp::modes(plain | rdp::level_of_detail), rdp::show(rdp::texel0), rdp::primitive_color(0)});
    const auto color = [&canvas](double step, unsigned highest) {
        Primitive it = textured_triangle(0, step, 1);
        it.highest_level = static_cast<std::uint8_t>(highest);
        canvas.run(rdp::triangle(it));
        return canvas.color(2, 0) & 0xFFU;
    };
    check(color(1, 2) == 0x11 && color(2, 2) == 0x22 && color(4, 2) == 0x33, "un niveau par doublement");
    check(color(16, 2) == 0x33 && color(4, 1) == 0x22, "au plus le dernier");
    // La fraction de niveau sert à passer de l'un à l'autre.
    canvas.run({rdp::modes(plain | rdp::two_cycles | rdp::level_of_detail),
                rdp::combine({.a = rdp::texel1, .b = rdp::texel0, .c = 13, .d = rdp::texel0}, {.d = rdp::one}, {.d = rdp::combined}, {.d = rdp::one})});
    check(color(1.5, 2) == 0x1A, "à mi-chemin, la moyenne"); // 0x11 + (0x22 - 0x11) / 2, arrondi
    check(color(3, 2) == 0x2B, "de même un niveau plus loin");

    // De près, une texture détaillée garde la fraction ; elle a un minimum.
    constexpr rdp::Word detail = rdp::Word{1} << 50U;
    canvas.run({rdp::modes(plain | detail | rdp::level_of_detail), rdp::combine({.a = rdp::one, .c = 13})});
    check(color(0.5, 2) == 0x80, "un demi-texel par point");
    canvas.run({rdp::primitive_color(0) | (rdp::Word{24} << 40U)});
    check(color(0.5, 2) == 0xC0, "au moins vingt-quatre trente-deuxièmes");
}

void yuv_is_converted() {
    Canvas canvas;
    canvas.put(0, {148, 0x50, 108, 0x90}); // U Y V Y
    canvas.run({rdp::command(0x2C, (rdp::Word{175} << 45U) | (rdp::Word{0x1FFU & static_cast<unsigned>(-43)} << 36U) |
                                       (rdp::Word{0x1FFU & static_cast<unsigned>(-89)} << 27U) | (rdp::Word{222} << 18U) | (rdp::Word{114} << 9U) | 42U)});
    load_row(canvas, TexelFormat::yuv, TexelSize::bits16, 4);
    // Le combineur finit la conversion : (texel - K4) * K5 + texel.
    draw_row(canvas, rdp::no_dither, rdp::show(rdp::texel0), 0, 2);
    // U - 128 = 20, V - 128 = -20 ; facteurs 351, -85, -177 et 445, en 1/256.
    check(canvas.color(0, 0) == ((0x50U - 27U) << 16U | (0x50U + 7U) << 8U | (0x50U + 35U)), "premier point");
    check(canvas.color(1, 0) == ((0x90U - 27U) << 16U | (0x90U + 7U) << 8U | (0x90U + 35U)), "le second partage ses couleurs");
    draw_row(canvas, rdp::no_dither | (rdp::Word{1} << 43U), rdp::show(rdp::texel0), 0, 1);
    check(canvas.color(0, 0) == 0x946C50, "ou laissé tel quel : U, V, Y");
}

void combiner_computes_one_equation() {
    Canvas canvas;
    canvas.run({rdp::modes(plain), rdp::primitive_color(0xC8643200), rdp::environment_color(0x640A0A80), rdp::combine({.a = rdp::primitive, .b = rdp::environment, .c = 12, .d = rdp::environment}),
                rdp::rectangle(0, 0, 4, 4)});
    // C : alpha de l'environnement, 0x80. (200 - 100) / 2 + 100, (100 - 10) / 2 + 10, (50 - 10) / 2 + 10.
    check(canvas.color(0, 0) == 0x96371E, "(A - B) * C + D");
    // Neuf bits, de -128 à 383 : un peu trop clair reste blanc, beaucoup trop
    // repasse sous zéro.
    canvas.run({rdp::primitive_color(0xFFFFFF00), rdp::environment_color(0x40FF0000),
                rdp::combine({.a = rdp::one, .c = rdp::environment, .d = rdp::primitive}), rdp::rectangle(0, 0, 4, 4)});
    check(canvas.color(0, 0) == 0xFF00FF, "débordements"); // 255 + 64 = 319 ; 255 + 255 = 510, soit -2 ; 255

    // Le second cycle reprend le résultat du premier.
    canvas.run({rdp::modes(plain | rdp::two_cycles), rdp::primitive_color(0x10203000), rdp::environment_color(0x01020300),
                rdp::combine({.d = rdp::primitive}, {.d = rdp::one}, {.a = rdp::one, .c = rdp::environment, .d = rdp::combined}, {.d = rdp::one}), rdp::rectangle(0, 0, 4, 4)});
    check(canvas.color(0, 0) == 0x112233, "deux cycles");
    // Le facteur C est signé : 256 y vaut -256.
    canvas.run({rdp::primitive_color(0x64646400), rdp::environment_color(0xC8C8C800),
                rdp::combine({.d = rdp::one}, {.d = rdp::one}, {.a = rdp::primitive, .c = rdp::combined, .d = rdp::environment}, {.d = rdp::one}), rdp::rectangle(0, 0, 4, 4)});
    check(canvas.color(0, 0) == 0x646464, "facteur signé");
    canvas.run({rdp::environment_color(0x01020300)});
    canvas.run({rdp::modes(plain), rdp::combine({.d = rdp::primitive}, {.d = rdp::one}, {.d = rdp::environment}, {.d = rdp::one}), rdp::rectangle(0, 0, 4, 4)});
    check(canvas.color(0, 0) == 0x010203, "un seul cycle prend les réglages du second");
}

// Le circuit traite les points à la chaîne : certaines entrées viennent du
// point voisin.
void combiner_sees_its_neighbours() {
    Canvas canvas;
    canvas.put(0, {0x10, 0x20, 0x40, 0x80, 1, 2, 3, 4});
    load_row(canvas, TexelFormat::intensity, TexelSize::bits8, 8);
    draw_row(canvas, plain, rdp::show(rdp::texel1), 0, 3);
    check(canvas.color(0, 0) == 0x202020 && canvas.color(2, 0) == 0x808080, "en un cycle, TEXEL1 est le texel du point suivant");
    // Une somme courante : combiné + texel, le combiné étant celui du point d'avant.
    draw_row(canvas, plain, rdp::combine({.d = 7}, {.d = 7}), 0, 1);
    draw_row(canvas, plain, rdp::combine({.a = rdp::one, .c = rdp::texel0, .d = rdp::combined}), 0, 3);
    check(canvas.color(0, 0) == 0x101010 && canvas.color(1, 0) == 0x303030 && canvas.color(2, 0) == 0x707070, "au premier cycle, COMBINED est le résultat du point précédent");
    // Au second cycle, les deux textures ont avancé d'un cran.
    canvas.run({rdp::tile(TexelFormat::intensity, TexelSize::bits8, 1, 0, 1, 0, {.mask = 2}), rdp::tile_size(16, 0, 28, 0, 1)});
    draw_row(canvas, plain | rdp::two_cycles, rdp::combine({}, {}, {.d = rdp::texel0}, {.d = rdp::one}), 4, 2);
    check(canvas.color(0, 0) == 0x101010 && canvas.color(1, 0) == 0x202020, "au second cycle, TEXEL0 est la seconde texture");
}

void copy_moves_texels() {
    Canvas canvas(TexelSize::bits16);
    canvas.put(0, {0x11, 0x11, 0x22, 0x22, 0x33, 0x33, 0x44, 0x44, 0x55, 0x55, 0x66, 0x66, 0x77, 0x77, 0x88, 0x88});
    canvas.run({rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 8, Canvas::texture), rdp::tile(TexelFormat::rgba, TexelSize::bits16, 2, 0),
                rdp::load_tile(0, 0, 28, 0), rdp::modes(rdp::copy_mode)});
    // Quatre points par cycle : la coordonnée avance de quatre à la fois.
    canvas.run(rdp::textured_rectangle(4, 0, 6 * 4, 0, 0, 0, 4, 1));
    check(canvas.half(0, 0) == 0 && canvas.half(1, 0) == 0x1111 && canvas.half(5, 0) == 0x5555 && canvas.half(6, 0) == 0x6666 && canvas.half(7, 0) == 0,
          "copie, bord droit compris");
    check(canvas.half(1, 1) == 0, "une hauteur nulle trace une ligne");
    canvas.run({rdp::modes(rdp::copy_mode | rdp::alpha_compare)});
    canvas.run(rdp::textured_rectangle(0, 4, 3 * 4, 4, 0, 0, 4, 1));
    check(canvas.half(0, 1) == 0x1111 && canvas.half(1, 1) == 0 && canvas.half(2, 1) == 0x3333, "un point sans alpha est sauté");

    // Vers une image à 8 bits, une couleur de palette n'a que son octet haut.
    Canvas bytes(TexelSize::bits8);
    bytes.put(0, {1, 2, 0, 1, 2, 0, 1, 2});
    bytes.put(0x40, {0x00, 0x00, 0x12, 0x34, 0x56, 0x78});
    bytes.run({rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 1, Canvas::texture + 0x40), rdp::tile(TexelFormat::rgba, TexelSize::bits4, 0, 0x800, 6),
               rdp::load_palette(0, 2, 6)});
    load_row(bytes, TexelFormat::indexed, TexelSize::bits8, 8);
    bytes.run({rdp::modes(rdp::copy_mode | rdp::palette)});
    bytes.run(rdp::textured_rectangle(0, 0, 7 * 4, 0, 0, 0, 8, 1));
    check(bytes.byte(0, 0) == 0x12 && bytes.byte(1, 0) == 0x56 && bytes.byte(2, 0) == 0 && bytes.byte(3, 0) == 0x12 && bytes.byte(4, 0) == 0x56 && bytes.byte(5, 0) == 0 && bytes.byte(7, 0) == 0x56,
          "copie avec palette, image à 8 bits");

    // Un texel de 16 bits, lui, y remplit deux points.
    Canvas halves(TexelSize::bits8);
    halves.put(0, {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0});
    load_row(halves, TexelFormat::rgba, TexelSize::bits16, 4);
    halves.run({rdp::modes(rdp::copy_mode)});
    halves.run(rdp::textured_rectangle(0, 0, 7 * 4, 0, 0, 0, 4, 1));
    check(halves.byte(0, 0) == 0x12 && halves.byte(1, 0) == 0x34 && halves.byte(2, 0) == 0x56 && halves.byte(7, 0) == 0xF0, "copie de 16 bits, image à 8 bits");
}

} // namespace

int main() {
    try {
        every_format_unpacks();
        palettes_give_the_colors();
        loads_agree_on_lines();
        coordinates_wrap_as_asked();
        filter_uses_three_points();
        perspective_divides_coordinates();
        distance_selects_a_level();
        yuv_is_converted();
        combiner_computes_one_equation();
        combiner_sees_its_neighbours();
        copy_moves_texels();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RDP, textures et combineur : OK\n";
    return 0;
}
