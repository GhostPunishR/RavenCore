#include "check.hpp"
#include "gpu_lists.hpp"
#include "ppu/raster/color_combiner.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>

/** Triangles à l'écran : pixels couverts, perspective, tests, mélange, combineurs et brouillard. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

using Values = std::array<float, 4>;
constexpr Color red{255, 0, 0, 255}, green{0, 255, 0, 255}, nothing{0, 0, 0, 0};
constexpr Values red_values{1, 0, 0, 1}, green_values{0, 1, 0, 1};

PlainVertex at(float x, float y, Values color, float z = -0.5F, float w = 1) { return {{(x / 32 - 1) * w, (y / 32 - 1) * w, z * w, w}, color}; }
Values bytes(int red_value, int green_value, int blue_value, int alpha = 255) {
    const auto real = [](int value) { return static_cast<float>(value) / 255.0F; };
    return {real(red_value), real(green_value), real(blue_value), real(alpha)};
}

void coverage_test() {
    // Deux triangles voisins en mélange additif : chaque pixel est dessiné une seule fois,
    // même quand le côté commun passe par le centre des pixels.
    for (const float shift : {0.0F, 0.5F, 0.3F}) {
        Drawing drawing;
        CommandList list;
        list.write(reg::blend_function, 0x1111'0000);  // source + image
        const auto color = bytes(100, 0, 0, 100);
        const std::array vertices{at(shift, shift, color),           at(40 + shift, shift, color),      at(shift, 40 + shift, color),
                                  at(shift, 40 + shift, color), at(40 + shift, shift, color), at(40 + shift, 40 + shift, color)};
        drawing.draw(vertices, std::move(list));
        check(drawing.count({100, 0, 0, 100}) == 1600, "aucun pixel doublé ni oublié");
    }
}

void window_test() {
    // Fenêtre de tracé décalée, puis découpages intérieur et extérieur.
    Drawing view;
    CommandList list;
    list.write(reg::viewport_width, to_float24(8)).write(reg::viewport_height, to_float24(4)).write(reg::viewport_position, 16U | 32U << 16U);
    view.fill(red_values, -0.5F, std::move(list));
    check(view.count(red) == 16 * 8 && view.pixel(16, 32) == red && view.pixel(31, 39) == red, "fenêtre de tracé");
    const auto scissor = [](std::uint32_t mode) {
        Drawing drawing;
        CommandList settings;
        settings.write(reg::scissor_mode, mode).write(reg::scissor_begin, 8U | 4U << 16U).write(reg::scissor_end, 15U | 7U << 16U);
        drawing.fill(red_values, -0.5F, std::move(settings));
        return std::pair{drawing.count(red), drawing.pixel(8, 4) == red && drawing.pixel(15, 7) == red};
    };
    check(scissor(0) == std::pair{4096U, true}, "sans découpage");
    check(scissor(3) == std::pair{32U, true}, "découpage intérieur");
    check(scissor(1) == std::pair{4096U - 32U, false}, "découpage extérieur");
}

void block_test() {
    // Un rectangle dont les bords coupent des blocs de 4 × 4, une image retournée ou non
    // dont la hauteur n'en est pas un multiple, et une zone interdite plus étroite qu'un
    // bloc : chaque pixel est peint une fois, à sa place en mémoire.
    for (const std::uint32_t height : {64U, 62U, 61U})
        for (const bool upside_down : {false, true})
            for (const unsigned helpers : {0U, 3U}) {
                Drawing drawing{helpers};
                CommandList list;
                list.write(reg::buffer_size, Drawing::size | (height - 1U) << 12U | (upside_down ? 1U << 24U : 0U));
                list.write(reg::scissor_mode, 1).write(reg::scissor_begin, 9U | 7U << 16U).write(reg::scissor_end, 10U | 30U << 16U);
                list.write(reg::blend_function, 0x1111'0000);  // source + image
                const auto color = bytes(100, 0, 0, 100);
                const std::array vertices{at(3, 5, color), at(50, 5, color), at(3, 41, color), at(50, 41, color)};
                drawing.draw(vertices, std::move(list), 1);
                bool placed = true;
                for (std::uint32_t row = 0; row < Drawing::size; ++row)
                    for (std::uint32_t x = 0; x < Drawing::size; ++x) {
                        const auto y = upside_down ? height - 1U - row : row;
                        const bool inside = x >= 3 && x < 50 && y >= 5 && y < 41 && !(x >= 9 && x <= 10 && y >= 7 && y <= 30);
                        const auto* found = drawing.memory.range(Drawing::color_address + TiledLayout{Drawing::size}.index(x, row) * 4U, 4).data();
                        placed = placed && pixel::Rgba8::read(found) == (inside ? Color{100, 0, 0, 100} : nothing);
                    }
                check(placed, "blocs coupés par un bord");
            }
}

void interpolation_test() {
    // Dégradé de gauche à droite : linéaire à w constant, resserré vers le sommet
    // lointain avec la perspective.
    const Values black{0, 0, 0, 1}, white{1, 1, 1, 1};
    const auto gradient = [&](float w) {
        Drawing drawing;
        const std::array vertices{at(0, 0, black), at(64, 0, white, -0.5F, w), at(0, 64, black), at(64, 64, white, -0.5F, w)};
        drawing.draw(vertices, {}, 1);
        std::array<int, 64> row{};
        for (std::uint32_t x = 0; x < 64; ++x) row[x] = drawing.pixel(x, 20).red;
        return row;
    };
    const auto matches = [](const std::array<int, 64>& row, float w) {
        for (std::size_t x = 0; x < row.size(); ++x) {
            const auto place = (static_cast<float>(static_cast<int>(x)) + 0.5F) / 64.0F;
            const auto expected = 255.0F * (place / w) / ((1.0F - place) + place / w);
            if (std::fabs(static_cast<float>(row[x]) - expected) > 1.0F) return false;
        }
        return true;
    };
    check(matches(gradient(1), 1), "dégradé à plat");
    check(matches(gradient(4), 4), "dégradé en perspective");
    // Couleur unie : celle du dernier sommet.
    Drawing flat;
    CommandList list;
    list.write(reg::flat_color, 1);
    const std::array vertices{at(0, 0, red_values), at(64, 0, red_values), at(0, 64, green_values)};
    flat.draw(vertices, std::move(list));
    check(flat.pixel(5, 5) == green && flat.count(red) == 0, "couleur unie");
}

void depth_test() {
    const auto compared = [](std::uint32_t function, float z) {
        Drawing drawing;
        CommandList first, second;
        first.write(reg::depth_color_mask, 0x1f11);  // toujours, écrit la profondeur
        drawing.fill(red_values, -0.5F, std::move(first));
        second.write(reg::depth_color_mask, 0x1f01 | function << 4U).write(reg::depth_read, 3);
        drawing.fill(green_values, z, std::move(second));
        return drawing.count(green) == 4096;
    };
    // L'échelle -1 donne une profondeur de 0 au plus près et de 1 au plus loin.
    check(compared(4, -0.25F) && !compared(4, -0.5F) && !compared(4, -0.75F), "plus petit");
    check(compared(5, -0.5F) && compared(7, -0.5F) && compared(2, -0.5F) && !compared(3, -0.5F), "égal");
    check(compared(6, -0.75F) && !compared(6, -0.25F) && !compared(0, -0.25F), "plus grand et jamais");

    // Valeurs écrites, et profondeur sans couleur.
    Drawing drawing;
    CommandList list;
    list.write(reg::depth_color_mask, 0x1011).write(reg::color_write, 0);
    drawing.fill(red_values, -0.25F, std::move(list));
    check(drawing.count(nothing) == 4096 && std::abs(static_cast<int>(drawing.depth(9, 9) & 0xff'ffffU) - 0x40'0000) <= 1, "profondeur seule");
    // Décalage, puis profondeur multipliée par w.
    Drawing shifted;
    CommandList offset;
    offset.write(reg::depth_color_mask, 0x1f11).write(reg::depth_offset, to_float24(0.125F));
    shifted.fill(red_values, -0.25F, std::move(offset));
    check(std::abs(static_cast<int>(shifted.depth(9, 9) & 0xff'ffffU) - 0x60'0000) <= 1, "décalage de profondeur");
    Drawing linear;
    CommandList buffer;
    buffer.write(reg::depth_color_mask, 0x1f11).write(reg::depth_per_pixel, 0);
    const std::array vertices{at(0, 0, red_values, -0.25F, 0.5F), at(64, 0, red_values, -0.25F, 0.5F), at(0, 64, red_values, -0.25F, 0.5F)};
    linear.draw(vertices, std::move(buffer));
    check(std::abs(static_cast<int>(linear.depth(9, 9) & 0xff'ffffU) - 0x20'0000) <= 1, "profondeur selon w");
}

void stencil_test() {
    const auto stencil = [](Drawing& drawing) { return drawing.depth(9, 9) >> 24U; };
    const auto settings = [](std::uint32_t function, std::uint32_t reference, std::uint32_t operations, std::uint32_t depth = 0xf00) {
        CommandList list;
        list.write(reg::stencil_test, 1U | function << 4U | 0xffU << 8U | reference << 16U | 0xffU << 24U).write(reg::stencil_operation, operations);
        list.write(reg::depth_color_mask, depth).write(reg::depth_read, 3);
        return list;
    };
    Drawing drawing;
    drawing.fill(red_values, -0.5F, settings(1, 0x40, 0x222));
    check(stencil(drawing) == 0x40 && drawing.count(red) == 4096, "remplacement");
    drawing.fill(green_values, -0.5F, settings(2, 0x41, 0x013));
    check(stencil(drawing) == 0x41 && drawing.count(green) == 0, "stencil refusé, puis augmenté");
    drawing.fill(green_values, -0.5F, settings(2, 0x41, 0x400));
    check(stencil(drawing) == 0x40 && drawing.count(green) == 4096, "stencil accepté, puis diminué");
    drawing.fill(red_values, -0.5F, settings(1, 0, 0x050, 0xf01));
    check(stencil(drawing) == 0xbf && drawing.count(red) == 0, "profondeur ratée : bits inversés");
}

void blending_test() {
    const auto blended = [](std::uint32_t function, Values under, Values over, std::uint32_t constant = 0) {
        Drawing drawing;
        drawing.fill(under);
        CommandList list;
        list.write(reg::blend_function, function).write(reg::blend_color, constant);
        drawing.fill(over, -0.5F, std::move(list));
        return drawing.pixel(20, 20);
    };
    const auto near = [](Color a, Color b) {
        return std::abs(a.red - b.red) <= 1 && std::abs(a.green - b.green) <= 1 && std::abs(a.blue - b.blue) <= 1 && std::abs(a.alpha - b.alpha) <= 1;
    };
    check(near(blended(0x7676'0000, bytes(200, 100, 0), bytes(0, 100, 200, 51)), {160, 100, 40, 214}), "transparence");
    check(blended(0x1111'0001, bytes(50, 200, 0), bytes(100, 100, 0)) == Color{50, 0, 0, 255}, "source moins image");
    check(blended(0x1111'0002, bytes(50, 200, 0), bytes(100, 100, 0)) == Color{0, 100, 0, 255}, "image moins source");
    check(blended(0x1111'0403, bytes(50, 200, 0, 10), bytes(100, 100, 0, 20)) == Color{50, 100, 0, 20}, "minimum et maximum");
    check(near(blended(0x010a'0000, bytes(10, 20, 30), bytes(200, 200, 200), 0x00ff'8000), {0, 100, 200, 255}), "couleur constante");
    // Composantes protégées, puis opérations logiques.
    const auto written = [](std::uint32_t number, std::uint32_t value, std::uint32_t operation) {
        Drawing drawing;
        drawing.fill(bytes(0xf0, 0x0f, 0xaa));
        CommandList list;
        list.write(number, value).write(reg::color_operation, operation).write(reg::color_read, 15);
        drawing.fill(bytes(0x3c, 0x3c, 0x3c, 0x3c), -0.5F, std::move(list));
        return drawing.pixel(20, 20);
    };
    check(written(reg::depth_color_mask, 0xa00, 0x100) == Color{0xf0, 0x3c, 0xaa, 0x3c}, "vert et alpha seuls");
    check(written(reg::logic_operation, 1, 0) == Color{0x30, 0x0c, 0x28, 0x3c}, "opération ET");
    check(written(reg::logic_operation, 11, 0) == Color{0xcc, 0x33, 0x96, 0xc3}, "opération OU exclusif");
    check(written(reg::logic_operation, 7, 0) == Color{0x0f, 0xf0, 0x55, 0x00}, "image inversée");
}

void alpha_test() {
    const auto kept = [](std::uint32_t function, int alpha) {
        Drawing drawing;
        CommandList list;
        list.write(reg::alpha_test, 1U | function << 4U | 128U << 8U);
        drawing.fill(bytes(255, 0, 0, alpha), -0.5F, std::move(list));
        return drawing.count(nothing) == 0;
    };
    check(kept(6, 129) && !kept(6, 128) && kept(7, 128) && kept(4, 127) && !kept(0, 200) && kept(1, 0), "test de l'alpha");
}

// Un seul étage : couleur du sommet, constante, couleur du sommet.
Color combined(std::uint32_t mode, Values color, std::uint32_t constant, std::uint32_t operands = 0, std::uint32_t scale = 0) {
    Drawing drawing;
    CommandList list;
    list.write(reg::blend_function, 0x0101'0000);
    Drawing::combiner(list, 0, 0x00e0'00e0, operands, mode, constant, scale);
    drawing.fill(color, -0.5F, std::move(list));
    return drawing.pixel(20, 20);
}

void combiner_test() {
    const auto color = bytes(200, 100, 50, 255);
    constexpr std::uint32_t constant = 0xff40'80ff;  // rouge 255, vert 128, bleu 64
    check(combined(0, color, constant) == Color{200, 100, 50, 255}, "remplacer");
    check(combined(1, color, constant) == Color{200, 50, 13, 255}, "multiplier");
    check(combined(2, color, constant) == Color{255, 228, 114, 255}, "ajouter");
    check(combined(3, color, constant) == Color{255, 100, 0, 255}, "ajouter moins un demi");
    check(combined(4, color, constant) == Color{212, 117, 61, 255}, "interpoler selon le troisième");
    check(combined(5, color, constant) == Color{0, 0, 0, 255}, "soustraire");
    check(combined(8, color, constant) == Color{255, 150, 63, 255}, "multiplier puis ajouter");
    check(combined(9, color, constant) == Color{200, 89, 22, 255}, "ajouter puis multiplier");
    check(combined(1, color, constant, 0, 1) == Color{255, 100, 26, 255}, "échelle de deux");
    // Produit scalaire : (0,57 × 1 - 0,22 × 0 - 0,61 × -0,5)
    const auto dot = combined(6, color, constant);
    check(dot.red == dot.green && dot.red == dot.blue && std::abs(dot.red - 222) <= 1, "produit scalaire");
    // Première source : 1 - rouge ; seconde : bleu de la constante.
    check(combined(2, color, constant, 0x0000'00c5) == Color{119, 119, 119, 255}, "composantes choisies");
}

void combiner_chain_test() {
    // Étage 0 : constante rouge, gardée en réserve. Étage 1 : constante verte. L'étage 1
    // lit encore l'ancienne réserve, l'étage 2 lit le rouge.
    const auto read_at = [](std::uint32_t reader) {
        Drawing drawing;
        CommandList list;
        list.write(reg::combiner_buffer, 0x1100).write(reg::combiner_buffer_color, 0xffff'0000);
        Drawing::combiner(list, 0, 0x000e'000e, 0, 0, 0xff00'00ff);
        for (std::uint32_t stage = 1; stage < 6; ++stage) {
            if (stage == reader) Drawing::combiner(list, stage, 0x000d'000d, 0, 0);
            else if (stage < reader) Drawing::combiner(list, stage, 0x000e'000e, 0, 0, 0xff00'ff00);
        }
        drawing.fill({1, 1, 1, 1}, -0.5F, std::move(list));
        return drawing.pixel(20, 20);
    };
    check(read_at(1) == Color{0, 0, 255, 255} && read_at(2) == red && read_at(5) == red, "réserve des combineurs");
}

// Ce que lisent les combineurs quand l'étage 0 prend la couleur d'une texture et l'alpha
// d'une autre, et les étages 1 et 2 ces sources-là.
std::array<bool, 3> read_by(std::uint32_t first, std::uint32_t second, std::uint32_t operands = 0) {
    GpuRegisters registers{};
    const std::array<std::array<std::uint32_t, 2>, 3> stages{{{0x0004'0003, 0}, {first, operands}, {second, 0}}};
    for (std::uint32_t number = 0; number < 6; ++number) {
        const auto values = number < stages.size() ? stages[number] : std::array{0x000f'000fU, 0U};
        std::ranges::copy(values, registers.begin() + static_cast<std::ptrdiff_t>(reg::combiner(number)));
    }
    registers[reg::combiner_buffer] = 0x1100;  // l'étage 0 passe dans la réserve
    ColorCombiner combiner;
    combiner.configure(registers);
    return {combiner.uses(ColorCombiner::texture_0), combiner.uses(ColorCombiner::texture_0 + 1U), combiner.uses(ColorCombiner::primary)};
}

void unread_stage_test() {
    constexpr std::uint32_t before = 0x000f'000f, constant = 0x000e'000e, reserve = 0x000d'000d;
    check(read_by(before, before) == std::array{true, true, false}, "étage lu en entier");
    check(read_by(constant, before) == std::array{false, false, false}, "étage que rien ne lit");
    check(read_by(before, constant) == std::array{false, false, false}, "deux étages que rien ne lit");
    check(read_by(0x000f'000e, before) == std::array{false, true, false}, "alpha seul");
    check(read_by(0x000e'000f, before) == std::array{true, false, false}, "couleur seule");
    check(read_by(0x000e'000f, before, 2) == std::array{false, true, false}, "alpha lu comme couleur");
    check(read_by(constant, reserve) == std::array{true, true, false}, "étage lu dans la réserve");
}

void gray_stage_test() {
    // Étage 0 : deux fois le rouge moins le vert, sur les trois couleurs. Étage 1 : ce gris
    // multiplie une constante.
    Drawing drawing;
    CommandList list;
    Drawing::combiner(list, 0, 0, 0x84, 5, 0, 1);
    Drawing::combiner(list, 1, 0x000f'00ef, 0, 1, 0xff40'80ff);
    drawing.fill(bytes(200, 120, 7), -0.5F, std::move(list));
    check(drawing.pixel(20, 20) == Color{160, 80, 40, 255}, "gris étendu aux trois couleurs");
}

void fog_test() {
    Drawing drawing;
    CommandList list;
    list.write(reg::combiner_buffer, 5).write(reg::fog_color, 0x0000'ff00).write(reg::fog_index, 0);
    // Part de la couleur : 1 à l'entrée 0, puis baisse de 1/128 par entrée.
    std::array<std::uint32_t, 128> table{};
    for (std::uint32_t index = 0; index < table.size(); ++index) table[index] = (2047U - index * 16U) << 13U | (0x2000U - 16U);
    list.burst(reg::fog_data, table, false);
    drawing.fill(red_values, -0.25F, std::move(list));
    const auto color = drawing.pixel(20, 20);
    check(std::abs(color.red - 191) <= 2 && std::abs(color.green - 64) <= 2 && color.blue == 0, "brouillard au quart");
}

// Une droite, à une profondeur de 0,25 : pente et départ ont 11 bits après la virgule.
void linear_fog_test() {
    const auto red_at = [](std::uint32_t mode, float slope, float offset) {
        Drawing drawing;
        CommandList list;
        const auto fixed = [](float value) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(value * 2048.0F)) & 0xffffU; };
        list.write(reg::combiner_buffer, mode).write(reg::fog_color, 0x0000'ff00);
        list.write(reg::fog_slope, fixed(slope)).write(reg::fog_offset, fixed(offset));
        drawing.fill(red_values, -0.25F, std::move(list));
        const auto color = drawing.pixel(20, 20);
        check(color.red + color.green == 255 && color.blue == 0 && color.alpha == 255, "le reste au brouillard, alpha intact");
        return color.red;
    };
    check(std::abs(red_at(1, 2, 0) - 128) <= 1 && std::abs(red_at(1, -1, 1) - 191) <= 1, "la part suit la droite");
    check(red_at(1, 7.5F, 0) == 255 && red_at(1, -8, 1) == 0, "entre 0 et 1");
    check(std::abs(red_at(0x1'0001, 1, 0) - 191) <= 1, "profondeur retournée");
    check(red_at(0, 0, 0) == 255 && red_at(3, 0, 0) == 255, "sans brouillard, la droite ne sert pas");
}

void image_format_test() {
    // Format sur 16 bits et image à l'endroit : la première ligne en mémoire est en bas.
    Drawing drawing;
    CommandList list;
    list.write(reg::color_format, 3U << 16U).write(reg::buffer_size, 64U | 63U << 12U);
    const std::array vertices{at(0, 0, red_values), at(8, 0, red_values), at(0, 8, red_values), at(8, 8, red_values)};
    drawing.draw(vertices, std::move(list), 1);
    const auto image = drawing.memory.range(Drawing::color_address, 64 * 64 * 2);
    const auto first = std::ranges::all_of(image.first(128), [&](const std::uint8_t& byte) { return byte == ((&byte - image.data()) % 2 == 0 ? 0x00 : 0xf8); });
    check(first && std::ranges::all_of(image.subspan(128), [](std::uint8_t byte) { return byte == 0; }), "RGB565, à l'endroit");
    // Une image hors de la mémoire n'est pas dessinée, et rien ne casse.
    Drawing outside;
    CommandList far;
    far.write(reg::color_address, (vram_begin + vram_size - 64U) >> 3U);
    outside.fill(red_values, -0.5F, std::move(far));
    CommandList odd;
    odd.write(reg::buffer_size, 0);
    outside.fill(red_values, -0.5F, std::move(odd));
    check(outside.count(nothing) == 4096, "image hors de la mémoire");
}

} // namespace

int main() {
    coverage_test();
    window_test();
    block_test();
    interpolation_test();
    depth_test();
    stencil_test();
    blending_test();
    alpha_test();
    combiner_test();
    combiner_chain_test();
    unread_stage_test();
    gray_stage_test();
    fog_test();
    linear_fog_test();
    image_format_test();
}
