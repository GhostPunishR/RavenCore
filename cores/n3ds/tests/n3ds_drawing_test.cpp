#include "ppu/memory_uses.hpp"
#include "ppu/raster/shared_table.hpp"

#include "check.hpp"
#include "gpu_lists.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <numeric>
#include <random>
#include <string>
#include <utility>
#include <vector>

/** Partage du tracé entre plusieurs fils : l'image est celle de tracés faits un à un. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

void uses_test() {
    constexpr MemoryUse image{100, 200, 7, true}, texture{150, 160}, other_layout{100, 200, 8, true}, shifted{150, 250, 7, true};
    check(!image.conflicts(image) && image.conflicts(texture) && texture.conflicts(image), "image relue comme texture");
    check(image.conflicts(other_layout) && image.conflicts(shifted), "même zone rangée autrement");
    check(!texture.conflicts(texture) && !texture.conflicts({150, 155}) && !image.conflicts({200, 300}), "deux lectures, ou deux zones voisines");
    check(!MemoryUse{100, 200, 7}.conflicts({100, 200, 7, true}), "profondeur lue par un tracé, écrite par un autre");
    MemoryUses first, second;
    first.add(image);
    first.add(image);
    first.add({5, 5});
    second.add(texture);
    check(first.size() == 1 && first.conflicts(second) && !first.conflicts_within(), "registre des zones");
    second.add_written(first);
    check(second.size() == 2 && second.conflicts_within(), "zones qui se gênent");
}

void shared_table_test() {
    SharedTable<int> table;
    table.edit() = 1;
    const auto* place = &*table;
    table.edit() = 2;
    check(*table == 2 && &*table == place, "table à un seul lecteur modifiée sur place");
    const auto kept = table;
    table.edit() = 3;
    check(*kept == 2 && *table == 3, "un relevé garde ses valeurs");
}

// Zone de la mémoire vidéo où tout se dessine et se relit.
constexpr std::uint32_t area_size = 0x1'0000;
constexpr std::uint32_t area_step = 0x1000;  // le quart d'une image de 64 × 64 pixels
constexpr std::uint32_t vertex_room = 0x400;

// Un tracé tiré au hasard : une image, une texture et des sommets pris dans la zone, qui
// peuvent se recouvrir.
struct RandomDraw {
    CommandList settings;
    std::uint32_t vertex_address{};
    std::vector<PlainVertex> vertices;

    RandomDraw(std::mt19937& random, std::uint32_t number) {
        const auto pick = [&random](std::uint32_t limit) { return static_cast<std::uint32_t>(random() % limit); };
        const auto one_of = [&](std::initializer_list<std::uint32_t> values) { return values.begin()[pick(static_cast<std::uint32_t>(values.size()))]; };
        const auto place = [&] { return vram_begin + pick(area_size / area_step - 3U) * area_step; };

        const auto width = one_of({64, 64, 64, 32});
        settings.write(reg::buffer_size, width | 63U << 12U | (pick(4) == 0 ? 0U : 1U) << 24U).write(reg::color_format, one_of({0x0002, 0x0002, 0x3'0000}));
        settings.write(reg::color_address, place() >> 3U).write(reg::depth_address, place() >> 3U);
        const bool deep = pick(3) == 0;  // teste et écrit la profondeur
        settings.write(reg::depth_color_mask, 0xf00U | (deep ? 0x1041U : 0U));
        settings.write(reg::blend_function, pick(2) == 0 ? 0x0101'0000U : 0x7676'0000U);
        settings.write(reg::viewport_width, to_float24(static_cast<float>(width) / 2.0F));

        const auto side = one_of({8, 32, 64});
        settings.write(reg::texture_config, 1).write(reg::texture_unit(0) + 1U, side | side << 16U).write(reg::texture_unit(0) + 2U, pick(2) == 0 ? 0x2206U : 0x2200U);
        settings.write(reg::texture_unit(0) + 4U, place() >> 3U).write(reg::texture_type(0), one_of({0, 0, 3, 7}));
        settings.write(reg::output_map + 1U, 0x1f10'0d0c);
        Drawing::combiner(settings, 0, pick(4) == 0 ? 0x000e'000eU : 0x0003'0003U, 0, 0, static_cast<std::uint32_t>(random()));

        // Une table récrite alors que les tracés précédents attendent peut-être encore.
        const bool foggy = pick(4) == 0;
        settings.write(reg::combiner_buffer, foggy ? 5U : 0U);
        if (foggy) {
            std::vector<std::uint32_t> table(128, pick(2048) << 13U);
            settings.write(reg::fog_index, 0).burst(reg::fog_data, table, false);
        }

        // Une carte d'ombre, dessinée ou relue, là où d'autres tracés sont passés.
        if (pick(5) == 0) settings.write(reg::color_operation, 3).write(reg::shadow_penumbra, 0x3c00);
        else settings.write(reg::color_operation, 0x100);
        for (std::uint32_t face = 1; face < 6; ++face) settings.write(reg::texture_unit(0) + 4U + face, place() >> 3U & 0x3f'ffffU);
        settings.write(reg::texture_shadow, one_of({1, 0x80'0000, 0xff'ffff}));
        if (pick(5) == 0) settings.write(reg::texture_unit(0) + 2U, one_of({0x2000'2206, 0x4000'2200})).write(reg::texture_type(0), 0);

        vertex_address = pick(8) == 0 ? place() : Drawing::vertex_address + number * vertex_room;
        vertices.resize(3U * (1U + pick(8)));
        for (auto& vertex : vertices) {
            for (std::size_t axis = 0; axis < 2; ++axis) vertex.position[axis] = static_cast<float>(pick(49)) / 16.0F - 1.5F;
            vertex.position[2] = -static_cast<float>(pick(16)) / 16.0F;
            for (auto& value : vertex.extra) value = static_cast<float>(pick(33)) / 16.0F;
        }
    }

    void append(CommandList& list) const {
        list.append(settings);
        list.write(reg::vertex_base, vertex_address >> 3U).write(reg::vertex_array, 0);
        list.write(reg::primitive_config, 0).write(reg::primitive_restart, 1);
        list.write(reg::vertex_count, static_cast<std::uint32_t>(vertices.size())).write(reg::draw_arrays, 1);
    }
};

std::vector<std::uint8_t> draw_all(std::span<const RandomDraw> draws, unsigned helpers, bool one_by_one) {
    Drawing drawing{helpers};
    const auto area = drawing.memory.range(vram_begin, area_size);
    std::iota(area.begin(), area.end(), std::uint8_t{});
    for (const auto& draw : draws) drawing.put(draw.vertex_address, draw.vertices);
    CommandList list;
    for (const auto& draw : draws) {
        draw.append(list);
        if (one_by_one) drawing.run(list);
        if (one_by_one) list = {};
    }
    if (!one_by_one) drawing.run(list);
    return {area.begin(), area.end()};
}

void random_order_test(std::uint32_t scenes) {
    for (std::uint32_t seed = 0; seed < scenes; ++seed) {
        std::mt19937 random{seed};
        std::vector<RandomDraw> draws;
        for (std::uint32_t number = 0; number < 24; ++number) draws.emplace_back(random, number);
        const auto expected = draw_all(draws, 0, true);
        for (const auto helpers : {0U, 1U, 3U})
            check(draw_all(draws, helpers, false) == expected, "scène " + std::to_string(seed) + ", " + std::to_string(helpers) + " fils de plus");
    }
}

// Le premier triangle recouvre de blanc les sommets du second : lus ensuite, ils ne
// forment plus rien.
void overwritten_vertices_test() {
    constexpr std::array<float, 4> white{1, 1, 1, 1}, red{1, 0, 0, 1};
    std::vector<PlainVertex> vertices;
    for (const auto& color : {white, red})
        for (const auto& [x, y] : {std::pair{-1.0F, -1.0F}, std::pair{3.0F, -1.0F}, std::pair{-1.0F, 3.0F}}) vertices.push_back({{x, y, -0.5F, 1}, color});
    for (const auto helpers : {0U, 3U}) {
        Drawing drawing{helpers};
        drawing.put(Drawing::color_address, vertices);
        CommandList list;
        list.write(reg::vertex_base, Drawing::color_address >> 3U).write(reg::vertex_array, 0);
        list.write(reg::vertex_count, 6).write(reg::draw_arrays, 1);
        drawing.run(list);
        check(drawing.count({255, 255, 255, 255}) == Drawing::size * Drawing::size, "sommets recouverts par leur propre tracé");
    }
}

// Assez de triangles et de réglages pour remplir plusieurs lots.
void long_list_test() {
    const auto picture = [](unsigned helpers) {
        Drawing drawing{helpers};
        std::mt19937 random{7};
        std::vector<PlainVertex> vertices(3000);
        for (auto& vertex : vertices) {
            for (std::size_t axis = 0; axis < 2; ++axis) vertex.position[axis] = static_cast<float>(random() % 65U) / 32.0F - 1.0F;
            for (auto& value : vertex.extra) value = static_cast<float>(random() % 17U) / 16.0F;
        }
        drawing.put(Drawing::vertex_address, vertices);
        CommandList list;
        list.write(reg::blend_function, 0x7676'0000);
        for (std::uint32_t first = 0; first < vertices.size(); first += 30) {
            list.write(reg::blend_color, first).write(reg::first_vertex, first).write(reg::vertex_count, 30).write(reg::draw_arrays, 1);
        }
        list.write(reg::first_vertex, 0).write(reg::vertex_count, 3000).write(reg::draw_arrays, 1);
        drawing.run(list);
        const auto bytes = drawing.memory.range(Drawing::color_address, Drawing::size * Drawing::size * 4U);
        return std::vector<std::uint8_t>{bytes.begin(), bytes.end()};
    };
    const auto expected = picture(0);
    check(picture(3) == expected && picture(1) == expected && std::ranges::count(expected, 0) < 1000, "longue liste");
}

// La liste s'interrompt quand le travail dépasse ce qu'une console peut faire, au même
// endroit quel que soit le nombre de fils.
void budget_test() {
    constexpr std::uint32_t count = 60'000;
    const auto drawn = [](unsigned helpers) {
        Drawing drawing{helpers};
        const std::array<PlainVertex, 3> corners{PlainVertex{{-1, -1, -0.5F, 1}, {0.004F, 0, 0, 0}}, PlainVertex{{3, -1, -0.5F, 1}, {0.004F, 0, 0, 0}},
                                                 PlainVertex{{-1, 3, -0.5F, 1}, {0.004F, 0, 0, 0}}};
        const std::array<std::uint8_t, 3> numbers{0, 1, 2};
        std::vector<std::uint8_t> indices;
        for (std::uint32_t triangle = 0; triangle < count / 3U; ++triangle) indices.insert(indices.end(), numbers.begin(), numbers.end());
        drawing.put(Drawing::vertex_address, corners);
        drawing.put(Drawing::index_address, indices);
        CommandList list;
        // Le stencil compte les triangles, modulo 256.
        list.write(reg::stencil_test, 0xff00'ff11).write(reg::stencil_operation, 6U << 8U).write(reg::index_list, Drawing::index_address - fcram_begin);
        list.write(reg::vertex_count, count).write(reg::draw_elements, 1);
        drawing.run(list);
        return drawing.depth(20, 20) >> 24U;
    };
    const auto expected = drawn(0);
    check(expected != (count / 3U) % 256U && drawn(1) == expected && drawn(3) == expected, "travail compté de même");
}

} // namespace

int main(int argc, char** argv) {
    uses_test();
    shared_table_test();
    random_order_test(argc > 1 ? static_cast<std::uint32_t>(std::atoi(argv[1])) : 60);
    overwritten_vertices_test();
    long_list_test();
    budget_test();
}
