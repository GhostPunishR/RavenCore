#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/gpu_registers.hpp"
#include "ppu/graphics_processor.hpp"
#include "ppu/pixel_format.hpp"
#include "ppu/tiling.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <span>
#include <vector>

/** Programmes et listes de commandes du processeur graphique écrits dans les tests. */
namespace ravenemu::n3ds::testing {

namespace reg = gpu_register;

// Flottant de 24 bits : un bit de signe, sept d'exposant, seize de fraction.
[[nodiscard]] constexpr std::uint32_t to_float24(float value) noexcept {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    if ((bits & 0x7fff'ffffU) == 0) return 0;
    return bits >> 31U << 23U | (((bits >> 23U & 0xffU) - 64U) & 0x7fU) << 16U | (bits >> 7U & 0xffffU);
}

namespace shader {
constexpr std::uint32_t temporary = 16, constant = 32;  // premiers numéros des opérandes

// Descripteur : composantes écrites (bit 3 : x), puis pour chaque source ses quatre
// composantes, x en tête, et son signe.
constexpr std::uint32_t xyzw = 0x1b;
[[nodiscard]] constexpr std::uint32_t descriptor(std::uint32_t mask = 15, std::uint32_t first = xyzw, std::uint32_t second = xyzw,
                                                 std::uint32_t third = xyzw, std::uint32_t negated = 0) noexcept {
    return mask | (negated & 1U) << 4U | first << 5U | (negated >> 1U & 1U) << 13U | second << 14U | (negated >> 2U & 1U) << 22U | third << 23U;
}
[[nodiscard]] constexpr std::uint32_t operation(std::uint32_t code, std::uint32_t destination, std::uint32_t first, std::uint32_t second = 0,
                                                std::uint32_t description = 0, std::uint32_t relative = 0) noexcept {
    return code << 26U | destination << 21U | relative << 19U | first << 12U | second << 7U | description;
}
// Déroulement : code, étiquette, longueur et bits propres à l'instruction.
[[nodiscard]] constexpr std::uint32_t flow(std::uint32_t code, std::uint32_t target = 0, std::uint32_t length = 0,
                                           std::uint32_t options = 0) noexcept {
    return code << 26U | options << 22U | target << 10U | length;
}
constexpr std::uint32_t add = 0, dot4 = 2, multiply = 8, reciprocal = 14, move_address = 18, move = 19;
constexpr std::uint32_t end = 0x22U << 26U;
} // namespace shader

class CommandList {
public:
    CommandList& write(std::uint32_t number, std::uint32_t value, std::uint32_t mask = 15) {
        words_.push_back(value);
        words_.push_back(number | mask << 16U);
        return *this;
    }
    // Plusieurs mots, tous dans le même registre ou dans des registres qui se suivent.
    CommandList& burst(std::uint32_t number, std::span<const std::uint32_t> values, bool following) {
        words_.push_back(values.front());
        words_.push_back(number | 15U << 16U | static_cast<std::uint32_t>(values.size() - 1U) << 20U | (following ? 1U << 31U : 0U));
        for (const auto value : values.subspan(1)) words_.push_back(value);
        if (words_.size() % 2U != 0) words_.push_back(0);
        return *this;
    }
    CommandList& append(const CommandList& other) {
        words_.insert(words_.end(), other.words_.begin(), other.words_.end());
        return *this;
    }
    CommandList& finish() { return write(reg::finish, 0x1234'5678); }
    [[nodiscard]] std::span<const std::uint32_t> words() const noexcept { return words_; }

private:
    std::vector<std::uint32_t> words_;
};

struct PlainVertex {
    std::array<float, 4> position{0, 0, 0, 1};
    std::array<float, 4> extra{1, 1, 1, 1};  // couleur ou coordonnées de texture
};

// Processeur graphique réglé pour dessiner dans une image de 64 × 64 pixels, avec un
// programme qui recopie la position et la couleur.
class Drawing {
public:
    static constexpr std::uint32_t size = 64;
    static constexpr std::uint32_t list_address = fcram_begin + 0x10'0000;
    static constexpr std::uint32_t vertex_address = fcram_begin + 0x1000;
    static constexpr std::uint32_t index_address = fcram_begin + 0x8000;
    static constexpr std::uint32_t texture_address = fcram_begin + 0x2'0000;
    static constexpr std::uint32_t color_address = vram_begin;
    static constexpr std::uint32_t depth_address = vram_begin + 0x1'0000;

    // `helpers` : fils qui peignent avec celui du test.
    explicit Drawing(unsigned helpers = DrawingThreads::suitable_helpers()) : processor(memory, helpers) {
        CommandList list;
        list.write(reg::viewport_width, to_float24(size / 2.0F)).write(reg::viewport_height, to_float24(size / 2.0F));
        list.write(reg::depth_scale, to_float24(-1.0F)).write(reg::depth_per_pixel, 1);
        list.write(reg::output_count, 2).write(reg::output_map, 0x0302'0100).write(reg::output_map + 1U, 0x0b0a'0908);
        for (std::uint32_t stage = 0; stage < 6; ++stage) combiner(list, stage, 0x000f'000f, 0, 0);
        list.write(reg::color_operation, 0x100).write(reg::blend_function, 0x0101'0000);
        list.write(reg::depth_color_mask, 0xf00).write(reg::color_write, 15).write(reg::depth_write, 3).write(reg::depth_format, 3);
        list.write(reg::color_format, 0x0002).write(reg::buffer_size, size | (size - 1U) << 12U | 1U << 24U);
        list.write(reg::color_address, color_address >> 3U).write(reg::depth_address, depth_address >> 3U);
        // Deux attributs de quatre flottants, dans un seul tableau.
        list.write(reg::vertex_base, fcram_begin >> 3U).write(reg::vertex_format, 0xff).write(reg::vertex_format + 1U, 1U << 28U);
        list.write(reg::vertex_array, vertex_address - fcram_begin).write(reg::vertex_array + 1U, 0x10);
        list.write(reg::vertex_array + 2U, 2U << 28U | sizeof(PlainVertex) << 16U);
        list.write(reg::index_list, (index_address - fcram_begin) | 1U << 31U);
        list.write(reg::vertex_program + 0x0bU, 0x7654'3210).write(reg::vertex_program + 0x0dU, 3);
        list.write(reg::geometry_program + 0x0bU, 0x7654'3210).write(reg::geometry_program + 0x0dU, 3);
        const std::array program{shader::operation(shader::move, 0, 0), shader::operation(shader::move, 1, 1), shader::end};
        const std::array descriptors{shader::descriptor()};
        vertex_program(list, program, descriptors);
        run(list);
    }

    static void combiner(CommandList& list, std::uint32_t stage, std::uint32_t sources, std::uint32_t operands, std::uint32_t modes,
                         std::uint32_t constant = 0, std::uint32_t scale = 0) {
        const std::array values{sources, operands, modes, constant, scale};
        list.burst(reg::combiner(stage), values, true);
    }
    static void program(CommandList& list, std::uint32_t registers, std::span<const std::uint32_t> code, std::span<const std::uint32_t> descriptors) {
        list.write(registers + 0x1bU, 0).burst(registers + 0x1cU, code, false);
        list.write(registers + 0x25U, 0).burst(registers + 0x26U, descriptors, false);
    }
    static void vertex_program(CommandList& list, std::span<const std::uint32_t> code, std::span<const std::uint32_t> descriptors) {
        program(list, reg::vertex_program, code, descriptors);
    }

    bool run(CommandList& list) {
        list.finish();
        put(list_address, list.words());
        return processor.run(list_address, static_cast<std::uint32_t>(list.words().size_bytes()));
    }
    template <class Values>
    void put(std::uint32_t address, const Values& values) {
        const auto bytes = std::as_bytes(std::span{values});
        std::memcpy(memory.range(address, static_cast<std::uint32_t>(bytes.size())).data(), bytes.data(), bytes.size());
    }
    // Dessine des sommets, avec les réglages de `list` en plus.
    void draw(std::span<const PlainVertex> vertices, CommandList list = {}, std::uint32_t primitive = 0) {
        put(vertex_address, vertices);
        list.write(reg::primitive_config, primitive << 8U).write(reg::primitive_restart, 1);
        list.write(reg::vertex_count, static_cast<std::uint32_t>(vertices.size())).write(reg::draw_arrays, 1);
        run(list);
    }
    // Rectangle qui couvre l'image, à la profondeur `z` (de -1, tout près, à 0).
    void fill(std::array<float, 4> color, float z = -0.5F, CommandList list = {}) {
        const std::array<PlainVertex, 4> corners{PlainVertex{{-1, -1, z, 1}, color}, PlainVertex{{1, -1, z, 1}, color},
                                                 PlainVertex{{-1, 1, z, 1}, color}, PlainVertex{{1, 1, z, 1}, color}};
        draw(corners, std::move(list), 1);
    }

    // Pixel compté depuis le bas à gauche.
    [[nodiscard]] Color pixel(std::uint32_t x, std::uint32_t y) {
        return pixel::Rgba8::read(memory.range(color_address + TiledLayout{size}.index(x, size - 1U - y) * 4U, 4).data());
    }
    [[nodiscard]] std::uint32_t depth(std::uint32_t x, std::uint32_t y) {
        std::uint32_t value = 0;
        std::memcpy(&value, memory.range(depth_address + TiledLayout{size}.index(x, size - 1U - y) * 4U, 4).data(), 4);
        return value;
    }
    [[nodiscard]] std::uint32_t count(Color color) {
        std::uint32_t number = 0;
        for (std::uint32_t y = 0; y < size; ++y)
            for (std::uint32_t x = 0; x < size; ++x) number += pixel(x, y) == color ? 1U : 0U;
        return number;
    }

    PhysicalMemory memory;
    GraphicsProcessor processor;
};

} // namespace ravenemu::n3ds::testing
