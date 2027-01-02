#include "check.hpp"
#include "gpu_lists.hpp"
#include "state_copy.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

/** Du tableau de sommets au triangle : attributs, primitives, découpe et programmes de primitives. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr Color red{255, 0, 0, 255}, green{0, 255, 0, 255}, blue{0, 0, 255, 255}, nothing{0, 0, 0, 0};
constexpr std::array<float, 4> red_values{1, 0, 0, 1}, green_values{0, 1, 0, 1}, blue_values{0, 0, 1, 1};

// Sommet d'une grille de 64 pixels, l'origine en bas à gauche.
PlainVertex at(float x, float y, std::array<float, 4> color = red_values) { return {{x / 32 - 1, y / 32 - 1, -0.5F, 1}, color}; }

void primitive_test() {
    const std::array corners{at(0, 0), at(32, 0), at(0, 32), at(32, 32), at(0, 64), at(32, 64)};
    Drawing list;
    list.draw(std::span{corners}.first(3));
    check(list.pixel(0, 0) == red && list.pixel(31, 31) == nothing, "un triangle");
    Drawing strip;
    strip.draw(corners, {}, 1);
    check(strip.count(red) == 32 * 64, "bande de quatre triangles");
    const std::array around{at(0, 0), at(32, 0), at(32, 32), at(16, 48), at(0, 32)};
    Drawing fan;
    fan.draw(around, {}, 2);
    check(fan.pixel(1, 1) == red && fan.pixel(30, 20) == red && fan.pixel(16, 46) == red && fan.pixel(1, 46) == nothing, "éventail");
}

void culling_test() {
    const std::array counterclockwise{at(0, 0), at(64, 0), at(0, 64)}, clockwise{at(0, 0), at(0, 64), at(64, 0)};
    const auto drawn = [](std::span<const PlainVertex> vertices, std::uint32_t mode) {
        Drawing drawing;
        CommandList list;
        list.write(reg::culling, mode);
        drawing.draw(vertices, std::move(list));
        return drawing.count(red) != 0;
    };
    check(drawn(counterclockwise, 0) && drawn(clockwise, 0), "les deux sens");
    check(!drawn(counterclockwise, 1) && drawn(clockwise, 1), "sens direct écarté");
    check(drawn(counterclockwise, 2) && !drawn(clockwise, 2), "sens inverse écarté");
    // Une bande garde le sens de son premier triangle.
    const std::array strip{at(0, 0), at(64, 0), at(0, 64), at(64, 64)};
    Drawing drawing;
    CommandList list;
    list.write(reg::culling, 2);
    drawing.draw(strip, std::move(list), 1);
    check(drawing.count(red) == 64 * 64, "sens dans une bande");
}

void index_test() {
    // Deux triangles désignés par numéros, sur un puis deux octets, avec un premier
    // sommet qui ne compte que pour les tracés sans numéros.
    const std::array vertices{at(0, 0), at(64, 0), at(0, 64), at(64, 64)};
    const std::array<std::uint8_t, 6> bytes{0, 1, 2, 2, 1, 3};
    const std::array<std::uint16_t, 6> halves{0, 1, 2, 2, 1, 3};
    for (const bool wide : {false, true}) {
        Drawing drawing;
        drawing.put(Drawing::vertex_address, vertices);
        if (wide) drawing.put(Drawing::index_address, halves);
        else drawing.put(Drawing::index_address, bytes);
        CommandList list;
        list.write(reg::index_list, (Drawing::index_address - fcram_begin) | (wide ? 1U << 31U : 0U));
        list.write(reg::first_vertex, 2).write(reg::vertex_count, 6).write(reg::draw_elements, 1);
        drawing.run(list);
        check(drawing.count(red) == 64 * 64, wide ? "numéros de deux octets" : "numéros d'un octet");
    }
    Drawing drawing;
    std::vector<PlainVertex> shifted{at(9, 9, blue_values), at(9, 9, blue_values)};
    shifted.insert(shifted.end(), vertices.begin(), vertices.end());
    drawing.put(Drawing::vertex_address, shifted);
    CommandList list;
    list.write(reg::first_vertex, 2).write(reg::primitive_config, 1U << 8U).write(reg::vertex_count, 4).write(reg::draw_arrays, 1);
    drawing.run(list);
    check(drawing.count(red) == 64 * 64, "premier sommet");
}

void attribute_format_test() {
    // Position en trois entiers courts, quatre octets sautés, couleur en octets : le
    // programme multiplie chacune par une constante.
    struct Packed {
        std::array<std::int16_t, 3> position;
        std::array<std::uint8_t, 6> skipped;
        std::array<std::uint8_t, 4> color;
    };
    const std::array<Packed, 4> vertices{Packed{{-100, -100, -50}, {}, {0, 255, 0, 255}}, Packed{{100, -100, -50}, {}, {0, 255, 0, 255}},
                                         Packed{{-100, 100, -50}, {}, {0, 255, 0, 255}}, Packed{{100, 100, -50}, {}, {0, 255, 0, 255}}};
    Drawing drawing;
    drawing.put(Drawing::vertex_address, vertices);
    CommandList list;
    list.write(reg::vertex_format, 0b1101'1010);  // trois entiers courts, quatre octets
    list.write(reg::vertex_array + 1U, 0x1c0).write(reg::vertex_array + 2U, 3U << 28U | sizeof(Packed) << 16U);
    const std::array program{shader::operation(shader::multiply, 0, shader::constant, 0), shader::operation(shader::multiply, 1, shader::constant + 1U, 1),
                             shader::end};
    const std::array descriptors{shader::descriptor()};
    Drawing::vertex_program(list, program, descriptors);
    // Constantes 0 et 1, en flottants de 32 bits : w d'abord.
    const auto real = [](float value) { return std::bit_cast<std::uint32_t>(value); };
    const std::array constants{real(1), real(0.01F), real(0.01F), real(0.01F), real(1 / 255.0F), real(1 / 255.0F), real(1 / 255.0F), real(1 / 255.0F)};
    list.write(reg::vertex_program + 0x10U, 1U << 31U).burst(reg::vertex_program + 0x11U, constants, false);
    list.write(reg::primitive_config, 1U << 8U).write(reg::vertex_count, 4).write(reg::draw_arrays, 1);
    drawing.run(list);
    check(drawing.count(green) == 64 * 64, "attributs entiers, octets sautés et constantes");
}

// Trois mots pour un attribut, la composante w en tête.
std::array<std::uint32_t, 3> packed(const std::array<float, 4>& value) {
    const auto x = to_float24(value[0]), y = to_float24(value[1]), z = to_float24(value[2]), w = to_float24(value[3]);
    return {w << 8U | z >> 16U, z << 16U | y >> 8U, y << 24U | x};
}

void fixed_attribute_test() {
    // La couleur vient d'une valeur fixe, puis tout le sommet vient de la liste.
    const std::array vertices{at(0, 0), at(64, 0), at(0, 64), at(64, 64)};
    Drawing fixed;
    CommandList list;
    list.write(reg::vertex_array + 1U, 0).write(reg::vertex_array + 2U, 1U << 28U | sizeof(PlainVertex) << 16U);
    list.write(reg::fixed_attribute_index, 1).burst(reg::fixed_attribute_data, packed(blue_values), true);
    fixed.draw(vertices, std::move(list), 1);
    check(fixed.count(blue) == 64 * 64, "attribut fixe");

    Drawing immediate;
    CommandList direct;
    direct.write(reg::primitive_config, 1U << 8U).write(reg::primitive_restart, 1).write(reg::attribute_count, 1);
    direct.write(reg::fixed_attribute_index, 15);
    for (const auto& vertex : vertices) {
        direct.burst(reg::fixed_attribute_data, packed(vertex.position), true);
        direct.burst(reg::fixed_attribute_data, packed(green_values), true);
    }
    immediate.run(direct);
    check(immediate.count(green) == 64 * 64, "sommets écrits dans la liste");
}

void fresh_register_test() {
    // o1 = v1 + r1, puis r1 = v1 : rien ne passe d'un sommet au suivant.
    const std::array<std::uint32_t, 4> code{shader::operation(shader::move, 0, 0), shader::operation(shader::add, 1, shader::temporary + 1U, 1),
                                            shader::operation(shader::move, shader::temporary + 1U, 1), shader::end};
    Drawing drawing;
    CommandList list;
    Drawing::vertex_program(list, code, std::array{shader::descriptor()});
    drawing.fill({0.2F, 0, 0, 1}, -0.5F, std::move(list));
    check(drawing.count({51, 0, 0, 255}) == 64 * 64, "registres à zéro au départ de chaque sommet");
}

void clipping_test() {
    // Un sommet derrière l'œil : la partie visible reste exacte.
    const std::array<PlainVertex, 3> behind{PlainVertex{{-4, -4, -0.5F, 1}, red_values}, PlainVertex{{4, -4, -0.5F, 1}, red_values},
                                            PlainVertex{{0, 20, 1, -2}, red_values}};
    Drawing drawing;
    drawing.draw(behind);
    check(drawing.count(red) == 64 * 64, "sommet derrière l'œil");
    // Devant (z > 0) et trop loin (z < -w) : rien.
    Drawing outside;
    outside.fill(red_values, 0.25F);
    outside.fill(red_values, -1.25F);
    check(outside.count(nothing) == 64 * 64, "hors de la profondeur visible");
    // Plan du programme : x ≥ 0.
    Drawing plane;
    CommandList list;
    list.write(reg::clip_enable, 1).write(reg::clip_plane, to_float24(1.0F));
    plane.fill(red_values, -0.5F, std::move(list));
    check(plane.count(red) == 32 * 64 && plane.pixel(32, 5) == red && plane.pixel(31, 5) == nothing, "plan de coupe");
}

// --- Programmes de primitives ---

void geometry_program(CommandList& list, std::span<const std::uint32_t> code, std::uint32_t inputs) {
    list.write(reg::geometry_config, 2).write(reg::separate_geometry, 1).write(reg::primitive_config, 3U << 8U);
    list.write(reg::geometry_program + 0x09U, 0x0800'0000U | (inputs - 1U));
    const std::array descriptors{shader::descriptor()};
    Drawing::program(list, reg::geometry_program, code, descriptors);
}
constexpr std::uint32_t emit = 0x2aU << 26U;
constexpr std::uint32_t next_vertex(std::uint32_t number, bool complete) { return 0x2bU << 26U | number << 24U | (complete ? 1U << 23U : 0U); }
constexpr std::uint32_t copy(std::uint32_t destination, std::uint32_t source) { return shader::operation(shader::move, destination, source); }

void point_program_test() {
    // Trois sommets dans les entrées v0 à v5 ; le programme échange leurs couleurs avec
    // une valeur fixe et sort un triangle.
    const std::array code{next_vertex(0, false), copy(0, 0), copy(1, 5), emit, next_vertex(1, false), copy(0, 2), copy(1, 5), emit,
                          next_vertex(2, true),  copy(0, 4), copy(1, 5), emit, shader::end};
    const std::array vertices{at(0, 0, green_values), at(64, 0, green_values), at(0, 64, blue_values)};
    Drawing drawing;
    CommandList list;
    geometry_program(list, code, 6);
    drawing.draw(vertices, std::move(list), 3);
    check(drawing.pixel(2, 2) == blue && drawing.count(blue) > 1900 && drawing.count(green) == 0, "programme par points");
}

void fixed_program_test() {
    // Quatre sommets posés à partir de la constante 10, deux constantes chacun.
    constexpr auto c = shader::constant + 10U;
    const std::array code{next_vertex(0, false), copy(0, c), copy(1, c + 1), emit, next_vertex(1, false), copy(0, c + 2), copy(1, c + 1), emit,
                          next_vertex(2, true),  copy(0, c + 4), copy(1, c + 1), emit, next_vertex(0, true), copy(0, c + 6), copy(1, c + 7), emit, shader::end};
    const std::array vertices{at(0, 0), at(64, 0), at(0, 64), at(64, 64, blue_values)};
    Drawing drawing;
    CommandList list;
    geometry_program(list, code, 1);
    list.write(reg::geometry_mode, 2U | 3U << 8U | 1U << 12U | 10U << 16U);
    drawing.draw(vertices, std::move(list), 3);
    check(drawing.pixel(2, 2) == red && drawing.pixel(62, 62).blue > 200, "primitive de taille fixe");
}

void variable_program_test() {
    // La liste de numéros donne la taille de chaque primitive ; seul le premier sommet
    // donne sa couleur, les autres leur position.
    constexpr auto c = shader::constant + 1U;
    const std::array code{next_vertex(0, false), copy(0, c), copy(1, c + 1), emit, next_vertex(1, false), copy(0, c + 2), copy(1, c + 1), emit,
                          next_vertex(2, true),  copy(0, c + 3), copy(1, c + 1), emit, shader::end};
    const std::array vertices{at(0, 0, green_values), at(64, 0), at(0, 64), at(64, 64, blue_values)};
    const std::array<std::uint16_t, 8> indices{3, 0, 1, 2, 3, 3, 2, 1};
    Drawing drawing;
    drawing.put(Drawing::vertex_address, vertices);
    drawing.put(Drawing::index_address, indices);
    CommandList list;
    geometry_program(list, code, 1);
    list.write(reg::geometry_mode, 1).write(reg::geometry_variable, 0);
    list.write(reg::vertex_count, 8).write(reg::draw_elements, 1);
    drawing.run(list);
    check(drawing.pixel(2, 2) == green && drawing.pixel(62, 62) == blue && drawing.count(green) + drawing.count(blue) == 64 * 64, "primitives de taille variable");
}

// --- Listes ---

void list_test() {
    // Une liste saute dans une autre, qui la continue.
    Drawing drawing;
    CommandList second;
    second.write(reg::blend_color, 0x1111).finish();
    constexpr auto other = Drawing::list_address + 0x1'0000;
    drawing.put(other, second.words());
    CommandList first;
    first.write(reg::list_size, static_cast<std::uint32_t>(second.words().size_bytes()) >> 3U).write(reg::list_address, other >> 3U);
    first.write(reg::list_jump, 1);
    check(drawing.run(first), "liste enchaînée");
    // Octets masqués : seul l'octet du milieu change.
    Drawing masked;
    CommandList partial;
    partial.write(reg::vertex_count, 0xffff'ff03).write(reg::vertex_count, 0, 0b1110);
    const std::array vertices{at(0, 0), at(64, 0), at(0, 64)};
    masked.put(Drawing::vertex_address, vertices);
    partial.write(reg::draw_arrays, 1);
    masked.run(partial);
    check(masked.pixel(1, 1) == red, "écriture par octets");
    // Une liste qui se rappelle sans fin et une liste tronquée se terminent.
    Drawing endless;
    CommandList loop;
    loop.write(reg::list_size, 0x100).write(reg::list_address, Drawing::list_address >> 3U).write(reg::list_jump, 1);
    endless.run(loop);
    const std::array<std::uint32_t, 2> truncated{0, reg::vertex_count | 255U << 20U};
    endless.put(Drawing::list_address, truncated);
    check(!endless.processor.run(Drawing::list_address, 8), "liste tronquée");
    check(!endless.processor.run(0x1000, 8), "liste hors de la mémoire");
}

// Entre deux listes, il manque deux sommets et la moitié d'un attribut.
void state_test() {
    const std::array vertices{at(0, 0), at(64, 0), at(0, 64), at(64, 64)};
    CommandList begin, end;
    begin.write(reg::primitive_config, 1U << 8U).write(reg::primitive_restart, 1).write(reg::attribute_count, 1);
    // Le brouillard cache la moitié de la couleur.
    begin.write(reg::combiner_buffer, 5).write(reg::fog_color, 0x0000'00ff).write(reg::fog_index, 0);
    begin.burst(reg::fog_data, std::vector<std::uint32_t>(128, 1024U << 13U), false);
    begin.write(reg::fixed_attribute_index, 15);
    std::vector<std::uint32_t> words;
    for (const auto& vertex : vertices)
        for (const auto& attribute : {vertex.position, green_values})
            for (const auto word : packed(attribute)) words.push_back(word);
    for (std::size_t index = 0; index < words.size(); ++index)
        (index < 13 ? begin : end).write(reg::fixed_attribute_data + static_cast<std::uint32_t>(index % 3), words[index]);

    Drawing first, second;
    first.run(begin);
    copy_state(first.processor, second.processor);
    check(second.count(nothing) == 64 * 64, "rien encore");
    first.run(end);
    second.run(end);
    const auto color = first.pixel(20, 20);
    check(color.red > 120 && color.red < 135 && color.green > 120 && color.green < 135, "couleur mêlée au brouillard");
    check(first.count(color) == 64 * 64 && second.count(color) == 64 * 64, "même image par l'état");
}

} // namespace

int main() {
    state_test();
    primitive_test();
    culling_test();
    index_test();
    attribute_format_test();
    fixed_attribute_test();
    fresh_register_test();
    clipping_test();
    point_program_test();
    fixed_program_test();
    variable_program_test();
    list_test();
}
