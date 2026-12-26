#include "check.hpp"
#include "display_list.hpp"

#include <exception>
#include <iostream>
#include <string>

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

namespace {

// Des couleurs unies, sans trame.
constexpr rdp::Word plain = rdp::no_dither | rdp::color_texture;
constexpr rdp::Word opaque_blend = rdp::blend(0, BlendColor::pixel, BlendAlpha::pixel, BlendColor::memory, BlendFactor::inverse_alpha) |
                                   rdp::blend(1, BlendColor::pixel, BlendAlpha::pixel, BlendColor::memory, BlendFactor::inverse_alpha);

void fill_repeats_its_word() {
    Canvas half(TexelSize::bits16);
    half.run({rdp::modes(rdp::fill_mode), rdp::fill_color(0x1234ABCD), rdp::rectangle(2 * 4, 1 * 4, 6 * 4, 3 * 4)});
    check(half.half(2, 1) == 0x1234 && half.half(3, 1) == 0xABCD && half.half(6, 3) == 0x1234, "remplissage : bords droit et bas compris");
    check(half.half(1, 1) == 0 && half.half(7, 1) == 0 && half.half(2, 0) == 0 && half.half(2, 4) == 0, "et rien autour");
    check(half.hidden(2, 1) == 0 && half.hidden(3, 1) == 3, "les bits cachés répètent le dernier bit");
    half.run({rdp::rectangle(3 * 4, 5 * 4, 4 * 4, 5 * 4)});
    check(half.half(2, 5) == 0 && half.half(3, 5) == 0xABCD && half.half(4, 5) == 0x1234 && half.half(5, 5) == 0, "départ sur un point impair");

    Canvas word(TexelSize::bits32);
    word.run({rdp::modes(rdp::fill_mode), rdp::fill_color(0x11223344), rdp::rectangle(4, 0, 8, 0)});
    check(word.color(1, 0) == 0x112233 && word.color(2, 0) == 0x112233 && word.color(3, 0) == 0, "image à 32 bits");

    Canvas byte(TexelSize::bits8);
    byte.run({rdp::modes(rdp::fill_mode), rdp::fill_color(0x11223344), rdp::rectangle(3 * 4, 0, 9 * 4, 0)});
    check(byte.byte(2, 0) == 0 && byte.byte(3, 0) == 0x44 && byte.byte(4, 0) == 0x11 && byte.byte(9, 0) == 0x22 && byte.byte(10, 0) == 0, "image à 8 bits");
}

void scissor_limits_drawing() {
    Canvas filled(TexelSize::bits16);
    filled.run({rdp::scissor(4, 4, 16, 8), rdp::modes(rdp::fill_mode), rdp::fill_color(~0U), rdp::rectangle(0, 0, 31 * 4, 15 * 4)});
    check(filled.half(0, 1) == 0 && filled.half(1, 1) != 0, "bord gauche de la zone de tracé");
    check(filled.half(4, 1) != 0 && filled.half(5, 1) == 0, "un remplissage atteint le bord droit");
    check(filled.half(1, 0) == 0 && filled.half(1, 2) == 0, "bords haut et bas");

    Canvas drawn;
    drawn.run({rdp::scissor(4, 4, 16, 8), rdp::modes(plain), rdp::show(rdp::primitive), rdp::primitive_color(0xFF0000FF), rdp::rectangle(0, 0, 124, 60)});
    check(drawn.color(1, 1) == 0xFF0000 && drawn.color(3, 1) == 0xFF0000 && drawn.color(4, 1) == 0, "un tracé ordinaire s'arrête avant");

    Canvas field(TexelSize::bits16);
    field.run({rdp::scissor(0, 0, 128, 64) | (rdp::Word{3} << 24U), rdp::modes(rdp::fill_mode), rdp::fill_color(~0U), rdp::rectangle(0, 0, 124, 60)});
    check(field.half(0, 0) == 0 && field.half(0, 1) != 0 && field.half(0, 2) == 0, "une ligne sur deux en entrelacé");

    // Hors de la mémoire, rien ne s'écrit et rien ne casse.
    Canvas outside;
    const std::uint32_t end = Rdram::standard_size;
    outside.run({rdp::color_image(TexelFormat::rgba, TexelSize::bits32, 32, end - 60), rdp::modes(rdp::fill_mode), rdp::fill_color(0x01020304),
                 rdp::rectangle(0, 0, 124, 60)});
    check(outside.ram.read<std::uint32_t>(end - 4) == 0x01020304, "jusqu'au dernier mot de la mémoire");
    outside.run({rdp::color_image(TexelFormat::rgba, TexelSize::bits32, 32, Canvas::image + 5), rdp::rectangle(0, 0, 0, 0)});
    check(outside.color(0, 0) == 0x010203, "une image commence sur un multiple de huit");
}

// Seize petits carrés par point, dont on compte un sur deux en damier.
void edges_are_counted_in_eighths() {
    Canvas canvas;
    // De 1,25 à 3,5 : six huitièmes, un point entier, quatre huitièmes.
    canvas.run({rdp::modes(plain | rdp::anti_alias), rdp::show(rdp::primitive), rdp::primitive_color(0x336699FF), rdp::rectangle(5, 0, 14, 4)});
    check(canvas.color(0, 0) == 0 && canvas.color(1, 0) == 0x336699 && canvas.color(3, 0) == 0x336699 && canvas.color(4, 0) == 0, "tout point touché s'écrit");
    check(canvas.coverage(1, 0) == 5 && canvas.coverage(2, 0) == 7 && canvas.coverage(3, 0) == 3, "la couverture se garde, moins un");

    Canvas sharp;
    sharp.run({rdp::modes(plain), rdp::show(rdp::primitive), rdp::primitive_color(0x336699FF), rdp::rectangle(5, 0, 14, 4)});
    check(sharp.color(1, 0) == 0 && sharp.color(2, 0) != 0 && sharp.color(3, 0) != 0, "sans anticrénelage, seul compte le coin haut gauche");

    // Sur 16 bits, la couverture prend le bit d'alpha et les bits cachés.
    Canvas half(TexelSize::bits16);
    half.run({rdp::modes(plain | rdp::anti_alias), rdp::show(rdp::primitive), rdp::primitive_color(0xFFFFFFFF), rdp::rectangle(5, 0, 14, 4)});
    check((half.half(1, 0) & 1U) == 1 && half.hidden(1, 0) == 1 && (half.half(3, 0) & 1U) == 0 && half.hidden(3, 0) == 3, "couverture sur trois bits");
}

[[nodiscard]] Primitive right_triangle() {
    // Le grand bord descend droit à x = 2, l'autre s'en écarte d'un point par ligne.
    Primitive it;
    it.top = 0;
    it.middle = it.bottom = 16;
    it.major = {rdp::fixed(2), 0};
    it.upper = {rdp::fixed(2), rdp::fixed(1)};
    return it;
}

void triangle_follows_its_edges() {
    Canvas canvas;
    canvas.run({rdp::modes(plain | rdp::anti_alias), rdp::show(rdp::primitive), rdp::primitive_color(0xFFFFFFFF)});
    canvas.run(rdp::triangle(right_triangle()));
    check(canvas.coverage(2, 0) == 1 && canvas.color(3, 0) == 0, "le sommet : deux huitièmes");
    check(canvas.coverage(2, 1) == 7 && canvas.coverage(3, 1) == 1 && canvas.color(4, 1) == 0, "ligne suivante");
    check(canvas.coverage(4, 3) == 7 && canvas.coverage(5, 3) == 1 && canvas.color(2, 4) == 0, "jusqu'en bas");

    // Un quart de point commencé avant le bord exact n'y est pas.
    Primitive shifted = right_triangle();
    shifted.major.x += 0x100;
    Canvas exact;
    exact.run({rdp::modes(plain | rdp::anti_alias), rdp::show(rdp::primitive), rdp::primitive_color(0xFFFFFFFF)});
    exact.run(rdp::triangle(shifted));
    check(exact.coverage(2, 3) == 5, "un bord gauche juste après un quart de point le laisse dehors");

    // En deux morceaux : le bord du bas repart de `middle`.
    Primitive bent;
    bent.middle = 8;
    bent.bottom = 16;
    bent.major = {rdp::fixed(2), 0};
    bent.upper = {rdp::fixed(6), 0};
    bent.lower = {rdp::fixed(10), 0};
    Canvas both;
    both.run({rdp::modes(plain), rdp::show(rdp::primitive), rdp::primitive_color(0xFFFFFFFF)});
    both.run(rdp::triangle(bent));
    check(both.color(5, 1) != 0 && both.color(6, 1) == 0 && both.color(9, 2) != 0 && both.color(10, 2) == 0, "bord du milieu, puis du bas");

    // Le même, retourné : le grand bord à droite.
    Primitive flipped = bent;
    flipped.major_on_left = false;
    flipped.major = {rdp::fixed(12), 0};
    Canvas mirrored;
    mirrored.run({rdp::modes(plain), rdp::show(rdp::primitive), rdp::primitive_color(0xFFFFFFFF)});
    mirrored.run(rdp::triangle(flipped));
    check(mirrored.color(5, 1) == 0 && mirrored.color(6, 1) != 0 && mirrored.color(11, 1) != 0 && mirrored.color(12, 1) == 0 && mirrored.color(9, 2) == 0,
          "grand bord à droite");
}

// Un point dont le coin est dehors prend sa couleur et sa profondeur au premier
// petit carré couvert : ici une demi-colonne plus loin.
void edge_points_are_sampled_inside() {
    Primitive it;
    it.middle = it.bottom = 16;
    it.major = {rdp::fixed(1.25), 0};
    it.upper = {rdp::fixed(6), 0};
    it.shaded = it.has_depth = true;
    it.shade[0] = {rdp::fixed(80), rdp::fixed(64), 0, 0};
    it.depth = {rdp::fixed(0x400), rdp::fixed(0x200), 0, 0};
    Canvas canvas;
    canvas.run({rdp::modes(plain | rdp::anti_alias | rdp::depth_update), rdp::show(rdp::shade)});
    canvas.run(rdp::triangle(it));
    check(canvas.color(1, 0) == 0x600000, "couleur du bord"); // 80 - 64 / 4 + 64 / 2
    check(canvas.color(2, 0) == 0x800000, "couleur du point entier voisin"); // 80 + 64 * 3 / 4
    check(canvas.depth_at(1, 0) >> 2U == (0x480U << 3U) >> 6U, "profondeur du bord");
}

// Quand le grand bord s'écarte vers l'extérieur, les valeurs se prennent à la
// dernière sous-ligne, là où il est le plus loin, et la pente verticale les
// ramène en haut de la ligne.
void outward_edges_start_lower() {
    const auto red_with = [](double slope) {
        Primitive it;
        it.middle = it.bottom = 16;
        it.major = {rdp::fixed(8), rdp::fixed(slope)};
        it.upper = {rdp::fixed(16), 0};
        it.shaded = true;
        it.shade[0] = {rdp::fixed(80), 0, 0, rdp::fixed(8)}; // une pente que rien d'autre ne confirme
        Canvas canvas;
        canvas.run({rdp::modes(plain), rdp::show(rdp::shade)});
        canvas.run(rdp::triangle(it));
        return canvas.color(14, 2) >> 16U;
    };
    check(red_with(0.25) == 80, "vers l'intérieur : en haut de la ligne");
    check(red_with(-0.25) == 74, "vers l'extérieur : trois quarts de ligne plus bas"); // 80 - 8 * 3 / 4
}

// Rouge = 10 x + 3 y, sur un triangle dont le grand bord a cette pente.
[[nodiscard]] Canvas shaded_plane(double edge_slope) {
    Primitive it;
    it.middle = it.bottom = 16;
    it.major = {rdp::fixed(8), rdp::fixed(edge_slope)};
    it.upper = {rdp::fixed(16), 0};
    it.shaded = true;
    it.shade[0] = {rdp::fixed(80), rdp::fixed(10), rdp::fixed(3 + 10 * edge_slope), rdp::fixed(3)};
    Canvas canvas;
    canvas.run({rdp::modes(plain), rdp::show(rdp::shade)});
    canvas.run(rdp::triangle(it));
    return canvas;
}

void colors_follow_their_plane() {
    for (const double slope : {0.0, 1.0, -1.0, -0.5}) {
        const Canvas canvas = shaded_plane(slope);
        for (std::uint32_t y = 0; y < 4; ++y) {
            for (std::uint32_t x = 12; x < 16; ++x) {
                check(canvas.color(x, y) == (10 * x + 3 * y) << 16U, "une couleur ne dépend pas de la pente du grand bord");
            }
        }
    }
}

void depth_hides_what_is_behind() {
    Canvas canvas;
    const auto draw = [&canvas](unsigned depth, std::uint32_t color, rdp::Word more = 0) {
        canvas.run({rdp::modes(plain | rdp::use_primitive_depth | rdp::depth_compare | rdp::depth_update | rdp::image_read | more), rdp::primitive_depth(depth, 0x10),
                    rdp::show(rdp::primitive), rdp::primitive_color(color), rdp::rectangle(0, 0, 8, 4)});
    };
    draw(0x1000, 0xFF0000FF);
    check(canvas.color(0, 0) == 0xFF0000, "rien devant : visible");
    // 0x8000 en 15.3 : aucun bit de tête à un, onze bits 0x200, pente 2^3.
    check(canvas.depth_at(0, 0) == 0x0801 && canvas.hidden_depth(0, 0) == 0, "profondeur sur quatorze bits, pente sur quatre");
    draw(0x2000, 0x00FF00FF);
    check(canvas.color(0, 0) == 0xFF0000 && canvas.depth_at(0, 0) == 0x0801, "derrière : caché");
    draw(0x0800, 0x0000FFFF);
    check(canvas.color(0, 0) == 0x0000FF, "devant : visible");
    draw(0x0800, 0x111111FF, rdp::depth_mode(DepthMode::transparent));
    check(canvas.color(0, 0) == 0x0000FF, "translucide : strictement devant");
    draw(0x0801, 0x222222FF, rdp::depth_mode(DepthMode::decal));
    check(canvas.color(0, 0) == 0x222222, "décalque : posé sur la surface");
    canvas.run({rdp::rectangle(12, 0, 16, 4)});
    canvas.run({rdp::primitive_depth(0x7FFF, 0x10), rdp::rectangle(12, 0, 16, 4)});
    check(canvas.color(3, 0) == 0, "mais pas sur le vide, même tout au fond");
    draw(0x0400, 0x333333FF, rdp::depth_mode(DepthMode::decal));
    check(canvas.color(0, 0) == 0x222222, "un décalque ne flotte pas devant");
    draw(0x2000, 0x444444FF, rdp::depth_mode(DepthMode::decal));
    check(canvas.color(0, 0) == 0x222222, "ni ne passe à travers");
    check(canvas.color(1, 0) == 0x222222 && canvas.color(2, 0) == 0, "tout le rectangle, et lui seul");

    // Loin, les bits de tête à un sont comptés : trois ici, puis onze bits.
    Canvas distant;
    distant.run({rdp::modes(plain | rdp::use_primitive_depth | rdp::depth_update), rdp::primitive_depth(0x7010, 0x10), rdp::show(rdp::primitive), rdp::rectangle(0, 0, 4, 4)});
    check(distant.depth_at(0, 0) == 0x6041, "au loin, plus de précision");
}

void depth_is_interpolated() {
    Primitive it = right_triangle();
    it.has_depth = true;
    it.depth = {rdp::fixed(0x100), rdp::fixed(0x10), 0, 0};
    Canvas canvas;
    canvas.run({rdp::modes(plain | rdp::depth_update), rdp::show(rdp::primitive)});
    canvas.run(rdp::triangle(it));
    // Pente de 0x10 : code 5. Profondeur 0x100 puis 0x110, sur 15.3 décalée de six bits.
    check(canvas.depth_at(2, 3) == ((0x20U << 2U) | 1U) && canvas.hidden_depth(2, 3) == 1, "au grand bord");
    check(canvas.depth_at(4, 3) == ((0x24U << 2U) | 1U), "deux points plus loin");
    check(canvas.depth_at(6, 3) == 0xFFFC, "hors du triangle");

    // Au plus loin possible, encore devant le vide.
    it.depth = {0x7FFFFFFF, 0, 0, 0};
    Canvas farthest;
    farthest.run({rdp::modes(plain | rdp::depth_compare), rdp::show(rdp::primitive), rdp::primitive_color(0xFFFFFFFF)});
    farthest.run(rdp::triangle(it));
    check(farthest.color(2, 3) != 0, "la profondeur maximale se voit sur un fond vide");
}

void blender_mixes_with_the_image() {
    Canvas canvas;
    const auto draw = [&canvas](std::uint32_t color, rdp::Word modes) {
        canvas.run({rdp::modes(plain | modes), rdp::show(rdp::primitive), rdp::primitive_color(color), rdp::rectangle(0, 0, 4, 4)});
    };
    draw(0xC86400FF, 0);
    draw(0x64C8FF80, opaque_blend | rdp::force_blend | rdp::image_read);
    check(canvas.color(0, 0) == 0x96967F, "moitié-moitié"); // (100 * 16 + 200 * 16) / 32, (255 * 16) / 32
    draw(0x102030FF, opaque_blend | rdp::force_blend | rdp::image_read);
    check(canvas.color(0, 0) == 0x102030, "un point opaque passe tel quel");

    const rdp::Word additive = rdp::blend(0, BlendColor::pixel, BlendAlpha::pixel, BlendColor::memory, BlendFactor::one);
    draw(0x00C80000, 0);
    draw(0x00C800FF, additive | rdp::force_blend | rdp::image_read);
    check(canvas.color(0, 0) == 0x008900, "une somme trop claire repasse par le noir"); // (200 * 31 + 200 * 32) / 32 - 256

    // Deux cycles : du brouillard, puis la couleur obtenue.
    canvas.run({rdp::fog_color(0x0000FF40)});
    draw(0xFF0000FF, rdp::two_cycles | rdp::force_blend | rdp::blend(0, BlendColor::fog, BlendAlpha::fog, BlendColor::pixel, BlendFactor::inverse_alpha) |
                         rdp::blend(1, BlendColor::pixel, BlendAlpha::pixel, BlendColor::memory, BlendFactor::inverse_alpha));
    check(canvas.color(0, 0) == 0xBF003F, "le brouillard d'abord"); // 255 * 24 / 32, 255 * 8 / 32
}

// Deux figures qui se partagent un point y mélangent leurs couleurs.
void edges_blend_by_coverage() {
    constexpr rdp::Word surface = plain | rdp::anti_alias | rdp::image_read | rdp::coverage_to_alpha | opaque_blend;
    Canvas empty;
    empty.run({rdp::modes(surface), rdp::show(rdp::primitive), rdp::primitive_color(0x646464FF), rdp::rectangle(0, 0, 2, 4)});
    check(empty.color(0, 0) == 0x323232 && empty.coverage(0, 0) == 4, "un demi-point sur un fond presque vide"); // 100 * 16 / 32

    Canvas halves;
    halves.run({rdp::modes(plain | rdp::anti_alias), rdp::show(rdp::primitive), rdp::primitive_color(0x646464FF), rdp::rectangle(0, 0, 2, 4)});
    check(halves.color(0, 0) == 0x646464 && halves.coverage(0, 0) == 3, "sans lire l'image, la couleur entière");
    halves.run({rdp::modes(surface), rdp::primitive_color(0xC8C8C8FF), rdp::rectangle(2, 0, 4, 4)});
    check(halves.color(0, 0) == 0x969696 && halves.coverage(0, 0) == 7, "l'autre moitié : moyenne, et point plein"); // (200 * 16 + 100 * 16) / 32
    halves.run({rdp::modes(surface), rdp::primitive_color(0x000000FF), rdp::rectangle(2, 0, 4, 4)});
    check(halves.color(0, 0) == 0, "sur un point plein, un bord remplace");

    halves.run({rdp::modes(surface | rdp::force_blend), rdp::rectangle(2, 0, 4, 4), rdp::rectangle(2, 0, 4, 4)});
    check(halves.coverage(0, 0) == 7, "la couverture s'arrête à plein");

    // À 16 bits, la couverture déjà là se relit aussi dans les bits cachés.
    Canvas hidden(TexelSize::bits16);
    hidden.run({rdp::modes(plain | rdp::anti_alias), rdp::show(rdp::primitive), rdp::primitive_color(0x404040FF), rdp::rectangle(0, 0, 2, 4), rdp::modes(surface),
                rdp::primitive_color(0xC0C0C0FF), rdp::rectangle(2, 0, 4, 4)});
    check(hidden.half(0, 0) == 0x8421 && hidden.hidden(0, 0) == 3, "deux moitiés sur 16 bits"); // (64 * 16 + 192 * 16) / 32 = 128

    Canvas stored;
    stored.run({rdp::modes(plain | rdp::anti_alias | rdp::coverage_mode(CoverageMode::full)), rdp::show(rdp::primitive), rdp::rectangle(0, 0, 2, 4)});
    check(stored.coverage(0, 0) == 7, "couverture forcée à plein");
    stored.run({rdp::modes(plain | rdp::anti_alias | rdp::image_read | rdp::coverage_mode(CoverageMode::wrap)), rdp::rectangle(0, 0, 2, 4)});
    check(stored.coverage(0, 0) == 3, "couverture ajoutée sur trois bits");
    stored.run({rdp::modes(plain | rdp::anti_alias | rdp::image_read | rdp::coverage_mode(CoverageMode::keep)), rdp::rectangle(0, 0, 4, 4)});
    check(stored.coverage(0, 0) == 3, "ou laissée telle quelle");
}

void alpha_selects_points() {
    Canvas canvas;
    const auto draw = [&canvas](std::uint32_t color, unsigned right, rdp::Word modes) {
        canvas.run({rdp::modes(plain | modes), rdp::blend_color(0x00000080), rdp::show(rdp::primitive), rdp::primitive_color(color), rdp::rectangle(0, 0, right, 4)});
    };
    draw(0xFF00007F, 4, rdp::alpha_compare);
    check(canvas.color(0, 0) == 0, "alpha sous le seuil : rien");
    draw(0xFF000080, 4, rdp::alpha_compare);
    check(canvas.color(0, 0) == 0xFF0000, "au seuil : écrit");
    draw(0x00FF0080, 4, rdp::anti_alias | rdp::coverage_times_alpha);
    check(canvas.color(0, 0) == 0x00FF00 && canvas.coverage(0, 0) == 3, "l'alpha réduit la couverture");
    draw(0x0000FF10, 4, rdp::anti_alias | rdp::coverage_times_alpha);
    check(canvas.color(0, 0) == 0x00FF00, "et peut l'annuler");
    draw(0xFFFF003F, 2, rdp::anti_alias | rdp::coverage_times_alpha);
    check(canvas.color(0, 0) == 0xFFFF00 && canvas.coverage(0, 0) == 0, "le produit est arrondi"); // (63 * 4 + 4) / 8 = 32, un huitième
    draw(0x0000FFFF, 4, rdp::anti_alias | rdp::coverage_times_alpha);
    check(canvas.color(0, 0) == 0x0000FF && canvas.coverage(0, 0) == 7, "un alpha de 255 la laisse entière");
}

// Une trame de quatre points sur quatre : « + » là où la couleur monte d'un cran.
[[nodiscard]] std::string dithered(rdp::Word dither, std::uint32_t red) {
    Canvas canvas(TexelSize::bits16);
    canvas.run({rdp::modes(dither | rdp::color_texture), rdp::show(rdp::primitive), rdp::primitive_color(red << 24U), rdp::rectangle(0, 0, 16, 16)});
    std::string pattern;
    for (std::uint32_t at = 0; at < 16; ++at) pattern += std::uint32_t{canvas.half(at % 4, at / 4)} >> 11U == red >> 3U ? '.' : '+';
    return pattern;
}

void dither_hides_the_lost_bits() {
    check(dithered(rdp::magic_dither, 0x83) == "+.+." ".+.." "..+." ".+.+", "carré magique, trois huitièmes de trop");
    check(dithered(rdp::magic_dither, 0x86) == "+.+." "++++" "++++" ".+.+", "carré magique, six huitièmes");
    check(dithered(rdp::bayer_dither, 0x83) == "+.+." ".+.+" "..+." "...+", "matrice de Bayer, trois huitièmes de trop");
    check(dithered(rdp::bayer_dither, 0x86) == "++++" "++++" "+.+." ".+.+", "matrice de Bayer, six huitièmes");
    check(dithered(rdp::no_dither, 0x87) == std::string(16, '.'), "sans trame, les bits perdus le sont");
}

} // namespace

int main() {
    try {
        fill_repeats_its_word();
        scissor_limits_drawing();
        edges_are_counted_in_eighths();
        triangle_follows_its_edges();
        colors_follow_their_plane();
        edge_points_are_sampled_inside();
        outward_edges_start_lower();
        depth_hides_what_is_behind();
        depth_is_interpolated();
        blender_mixes_with_the_image();
        edges_blend_by_coverage();
        alpha_selects_points();
        dither_hides_the_lost_bits();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RDP, tracé : OK\n";
    return 0;
}
