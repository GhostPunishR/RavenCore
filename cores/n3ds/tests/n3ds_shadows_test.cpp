#include "gpu_lists.hpp"
#include "ppu/raster/shadow_map.hpp"

#include "check.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>
#include <vector>

/** Ombres portées du PICA200 : dessin d'une carte d'ombre, puis sa lecture par une texture. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr std::array<float, 4> obstacle{1, 0, 1, 1};  // sans vert

constexpr std::array<float, 4> edge(float light) { return {0, light, 0, 1}; }
constexpr std::uint32_t half(float value) {  // flottant de 16 bits, pour des puissances de deux et leurs sommes
    const auto bits = std::bit_cast<std::uint32_t>(value);
    return value == 0.0F ? 0U : (bits >> 16U & 0x8000U) | ((bits >> 23U & 0xffU) - 112U) << 10U | (bits >> 13U & 0x3ffU);
}

// --- Dessin de la carte ---

struct ShadowDrawingTest {
    Drawing drawing;

    ShadowDrawingTest() {
        std::ranges::fill(drawing.memory.range(Drawing::color_address, 64 * 64 * 4), std::uint8_t{0xff});
        CommandList list;
        // Mélange, masque et tests de fin de tracé : tous ignorés.
        list.write(reg::alpha_test, 1).write(reg::stencil_test, 1).write(reg::color_operation, 3).write(reg::blend_function, 0x7676'0000).write(reg::depth_color_mask, 0x1041 | 0x100);
        penumbra(list, 0, 1);
        drawing.run(list);
    }
    static void penumbra(CommandList& list, float scale, float bias) { list.write(reg::shadow_penumbra, half(scale + bias) | half(-scale) << 16U); }
    // `depth` : de 0, contre la lumière, à 1.
    void draw(std::array<float, 4> color, float depth, CommandList list = {}) { drawing.fill(color, -depth, std::move(list)); }
    [[nodiscard]] std::span<const std::uint8_t> bytes(std::uint32_t x, std::uint32_t y) {
        return drawing.memory.range(Drawing::color_address + TiledLayout{64}.index(x, 63 - y) * 4U, 4);
    }
    [[nodiscard]] ShadowTexel texel() { return ShadowTexel::of(drawing.pixel(20, 20)); }
};

bool near(std::uint32_t value, double wanted, double tolerance) { return std::fabs(static_cast<double>(value) - wanted) <= tolerance; }

void drawing_test() {
    ShadowDrawingTest map;
    map.draw(obstacle, 0.75F);
    const auto bytes = map.bytes(20, 20);
    check(bytes[0] == 0xbf && bytes[1] == 0xff && bytes[2] >= 0xfe && bytes[3] == 0xff, "profondeur, bits forts d'abord, puis lumière");
    map.draw(obstacle, 0.875F);
    check(near(map.texel().depth, 0.75 * 0xff'ffff, 2), "un obstacle caché ne compte pas");
    map.draw(obstacle, 0.5F);
    check(near(map.texel().depth, 0.5 * 0xff'ffff, 2) && map.texel().light == 0xff, "le plus proche reste, sans toucher à la lumière");

    // Le bord d'une ombre baisse la lumière et laisse la profondeur.
    map.draw(edge(0.5F), 0.25F);
    check(near(map.texel().depth, 0.5 * 0xff'ffff, 2) && map.texel().light == 128, "bord");
    map.draw(edge(0.75F), 0.25F);
    check(map.texel().light == 128, "un bord plus clair ne rend pas de lumière");
    map.draw(edge(0.25F), 0.625F);
    check(map.texel().light == 128, "un bord derrière l'obstacle ne compte pas");

    // part / (décalage + échelle × (1 − profondeur dessinée / profondeur gardée))
    const auto light = [](float scale, float bias, float drawn) {
        ShadowDrawingTest other;
        other.draw(obstacle, 0.5F);
        CommandList list;
        ShadowDrawingTest::penumbra(list, scale, bias);
        other.draw(edge(0.25F), drawn, std::move(list));
        return other.texel().light;
    };
    check(light(0, 1, 0.25F) == 64 && light(0, 2, 0.25F) == 32 && light(0, 0.5F, 0.25F) == 128, "décalage seul");
    check(near(light(2, 1, 0.25F), 64 / 2.0, 1) && near(light(2, 1, 0.375F), 64 / 1.5, 1) && near(light(-1, 1, 0.25F), 64 / 0.5, 1), "échelle");
    check(light(0, 0.125F, 0.25F) == 255 && light(-4, 1, 0.25F) == 0, "bornes");
}

// --- Lecture ---

// Une carte de 8 × 8, relue sur toute l'image à des coordonnées fixes.
struct ShadowReading {
    Drawing drawing;
    std::uint32_t parameters = 0x2000'2200;  // type « ombre », répétition

    void fill(std::uint32_t address, float depth, std::uint8_t light) {
        for (std::uint32_t place = 0; place < 64; ++place) put(address, place, depth, light);
    }
    // `place` : rang du point dans son pavé.
    void put(std::uint32_t address, std::uint32_t place, float depth, std::uint8_t light) {
        pixel::Rgba8::write(drawing.memory.range(address + place * 4U, 4).data(), ShadowTexel{ShadowTexel::depth_of(depth), light}.color());
    }
    Color read(std::array<float, 3> coordinates, float bias = 0, bool divides = false, std::uint32_t border = 0) {
        CommandList list;
        list.write(reg::output_map + 1U, 0x1f10'0d0c).write(reg::texture_config, 1).write(reg::texture_unit(0), border);
        list.write(reg::texture_unit(0) + 1U, 8U | 8U << 16U).write(reg::texture_unit(0) + 2U, parameters);
        for (std::uint32_t face = 0; face < 6; ++face)
            list.write(reg::texture_unit(0) + 4U + face, ((Drawing::texture_address + face * 0x100U) >> 3U) & (face == 0 ? ~0U : 0x3f'ffffU));
        list.write(reg::texture_type(0), 0);
        list.write(reg::texture_shadow, (static_cast<std::uint32_t>(bias * 16777216.0F) & 0xff'fffeU) | (divides ? 0U : 1U));
        Drawing::combiner(list, 0, 0x0003'0003, 0, 0);
        drawing.fill({coordinates[0], coordinates[1], coordinates[2], 0}, -0.5F, std::move(list));
        return drawing.pixel(20, 20);
    }
};
constexpr Color gray(std::uint8_t light) { return {light, light, light, light}; }

void reading_test() {
    ShadowReading map;
    map.fill(Drawing::texture_address, 0.5F, 100);
    check(map.read({0.5F, 0.5F, 0.25F}) == gray(100), "devant l'obstacle : la lumière gardée");
    check(map.read({0.5F, 0.5F, 0.75F}) == gray(0), "derrière : aucune");
    check(map.read({0.5F, 0.5F, 0.75F}, 0.375F) == gray(100) && map.read({0.5F, 0.5F, 0.75F}, 0.125F) == gray(0), "marge");
    check(map.read({0.5F, 0.5F, -1}) == gray(100) && map.read({0.5F, 0.5F, 0.25F}, 0.5F) == gray(100), "devant la lumière");
    map.fill(Drawing::texture_address, 1, 255);
    check(map.read({0.5F, 0.5F, 5}) == gray(255), "carte vide : éclairé, même au loin");

    // Un point à gauche dans l'ombre, son voisin éclairé : comparés, puis mêlés.
    map.fill(Drawing::texture_address, 1, 255);
    const auto column = [&](std::uint32_t x) {
        for (std::uint32_t y = 0; y < 8; ++y) map.put(Drawing::texture_address, TiledLayout{8}.index(x, y), 0.25F, 255);
    };
    column(2);
    check(map.read({2.5F / 8, 0.5F, 0.5F}) == gray(0) && map.read({3.25F / 8, 0.5F, 0.5F}) == gray(255), "point le plus proche");
    map.parameters |= 6;
    check(std::abs(map.read({3.25F / 8, 0.5F, 0.5F}).red - 191) <= 1 && std::abs(map.read({3 / 8.0F, 0.5F, 0.5F}).red - 128) <= 1, "quatre voisins mêlés");
    map.parameters = 0x2000'1100;
    check(map.read({2.5F / 8 * 0.5F, 0.25F, 0.5F}, 0, true) == gray(0) && map.read({2.5F / 8 * 0.5F, 0.25F, 0.5F}) == gray(255), "divisées par la profondeur");
    check(map.read({2, 0.5F, 0.5F}, 0, false, 0xffff'ffff) == gray(255) && map.read({2, 0.5F, 0.5F}) == gray(0), "hors de la carte, la couleur du bord");
}

// Six cartes autour d'une lampe : la face vient de la direction, la profondeur de sa plus
// grande composante.
void cube_test() {
    ShadowReading map;
    map.parameters = 0x4000'2200;
    for (std::uint32_t face = 0; face < 6; ++face) map.fill(Drawing::texture_address + face * 0x100U, 0.5F, static_cast<std::uint8_t>(10 + face));
    constexpr std::array<std::array<float, 3>, 6> directions{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    for (std::size_t face = 0; face < directions.size(); ++face) {
        const auto along = [&](float length) {
            auto direction = directions[face];
            for (auto& value : direction) value *= length;
            direction[(face / 2 + 1) % 3] = 0.125F;
            return direction;
        };
        check(map.read(along(0.25F)) == gray(static_cast<std::uint8_t>(10 + face)), "face éclairée");
        check(map.read(along(0.75F)) == gray(0) && map.read(along(0.75F), 0.375F).red == 10 + face, "face dans l'ombre, et marge");
    }
}

// Une carte dessinée puis relue dans la même liste : l'ombre d'un obstacle sur le fond.
void whole_shadow_test() {
    ShadowDrawingTest map;
    const auto corner = [](float x, float y) { return PlainVertex{{x, y, -0.25F, 1}, obstacle}; };
    map.drawing.draw(std::array{corner(-0.5F, -0.5F), corner(0.5F, -0.5F), corner(-0.5F, 0.5F), corner(0.5F, 0.5F)}, {}, 1);
    CommandList list;
    list.write(reg::color_operation, 0x100).write(reg::blend_function, 0x0101'0000).write(reg::depth_color_mask, 0xf00);
    list.write(reg::alpha_test, 0).write(reg::stencil_test, 0);
    list.write(reg::color_address, Drawing::texture_address >> 3U).write(reg::output_map + 1U, 0x1f10'0d0c).write(reg::texture_config, 1);
    list.write(reg::texture_unit(0) + 1U, 64U | 64U << 16U).write(reg::texture_unit(0) + 2U, 0x2000'2200);
    list.write(reg::texture_unit(0) + 4U, Drawing::color_address >> 3U).write(reg::texture_type(0), 0).write(reg::texture_shadow, 1);
    Drawing::combiner(list, 0, 0x0003'0003, 0, 0);
    const auto ground = [](float x, float y) { return PlainVertex{{x, y, -0.5F, 1}, {(x + 1) / 2, (y + 1) / 2, 0.5F, 0}}; };
    map.drawing.draw(std::array{ground(-1, -1), ground(1, -1), ground(-1, 1), ground(1, 1)}, std::move(list), 1);
    const auto at = [&](std::uint32_t x, std::uint32_t y) {
        return pixel::Rgba8::read(map.drawing.memory.range(Drawing::texture_address + TiledLayout{64}.index(x, 63 - y) * 4U, 4).data());
    };
    check(at(32, 32) == gray(0) && at(17, 46) == gray(0) && at(14, 32) == gray(255) && at(32, 50) == gray(255), "l'ombre a la forme de l'obstacle");
}

} // namespace

int main() {
    drawing_test();
    reading_test();
    cube_test();
    whole_shadow_test();
    return 0;
}
