#include "ppu/display.hpp"
#include "ppu/memory_fill.hpp"

#include "check.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

/** Les écrans : formats, sens et tampons, et le remplissage de la mémoire vidéo. */
namespace {

using namespace ravenemu::n3ds;
using ravenemu::testing::check;
namespace reg = display_register;

struct Display {
    PhysicalMemory memory;
    VideoRegisters registers;

    std::uint32_t& gpu(Screen screen, std::uint32_t offset) { return registers.gpu(reg::begin(screen) + offset); }
    void write(std::uint32_t address, std::initializer_list<std::uint8_t> bytes) {
        std::ranges::copy(bytes, memory.range(address, static_cast<std::uint32_t>(bytes.size())).begin());
    }
    std::vector<std::uint32_t> picture(Screen screen) {
        std::vector<std::uint32_t> output(std::size_t{screen_width(screen)} * screen_height, 0xffff'ffffU);
        read_screen(memory, registers, screen, output);
        return output;
    }
};

constexpr std::uint32_t normal_width = 0x20;  // écran du haut en 400 colonnes, sans relief

void formats_test() {
    const auto pixel = [](std::uint32_t format, std::initializer_list<std::uint8_t> bytes) {
        Display display;
        display.gpu(Screen::top, reg::left_0) = vram_begin;
        display.gpu(Screen::top, reg::stride) = 240 * 4;
        display.gpu(Screen::top, reg::format) = normal_width | format;
        display.write(vram_begin, bytes);  // premier pixel du tampon : en bas à gauche
        return display.picture(Screen::top)[239 * 400];
    };
    check(pixel(0, {0xff, 0x33, 0x22, 0x11}) == 0x11'2233, "RGBA8");
    check(pixel(1, {0x33, 0x22, 0x11}) == 0x11'2233, "RGB8");
    check(pixel(2, {0x00, 0xf8}) == 0xff'0000 && pixel(2, {0xe0, 0x07}) == 0x00'ff00 && pixel(2, {0x01, 0x00}) == 0x00'0008, "RGB565");
    check(pixel(3, {0xc1, 0x07}) == 0x00'ff00 && pixel(3, {0x3f, 0x00}) == 0x00'00ff, "RGB5A1");
    check(pixel(4, {0x3f, 0x12}) == 0x11'2233, "RGBA4");
}

void layout_test() {
    // Colonne 2, troisième pixel depuis le bas, dans le second tampon de l'écran du bas.
    Display display;
    constexpr std::uint32_t stride = 240 * 3 + 16;
    display.gpu(Screen::bottom, reg::left_1) = fcram_begin + 0x100;
    display.gpu(Screen::bottom, reg::select) = 1;
    display.gpu(Screen::bottom, reg::stride) = stride;
    display.gpu(Screen::bottom, reg::format) = 1;
    display.write(fcram_begin + 0x100 + 2 * stride + 2 * 3, {0x33, 0x22, 0x11});
    const auto picture = display.picture(Screen::bottom);
    check(picture[237 * 320 + 2] == 0x11'2233 && std::ranges::count(picture, 0U) == 320 * 240 - 1, "tampon tourné");
}

void wide_test() {
    Display display;
    display.gpu(Screen::top, reg::left_0) = vram_begin;
    display.gpu(Screen::top, reg::stride) = 240 * 3;
    display.gpu(Screen::top, reg::format) = 1;
    display.write(vram_begin + 799 * 240 * 3, {0x00, 0x00, 0xfe});
    check(display.picture(Screen::top)[239 * 400 + 399] == 0x7f'0000, "800 colonnes : moyenne de deux");
}

void outside_test() {
    // Un tampon qui sort de la mémoire laisse du noir et ne lit rien d'autre.
    Display display;
    display.gpu(Screen::top, reg::left_0) = vram_begin + vram_size - 720;
    display.gpu(Screen::top, reg::stride) = 720;
    display.gpu(Screen::top, reg::format) = normal_width | 1U;
    display.write(vram_begin + vram_size - 720, {1, 2, 3});
    const auto picture = display.picture(Screen::top);
    check(picture[239 * 400] == 0x03'0201 && std::ranges::count(picture, 0U) == 400 * 240 - 1, "tampon hors de la mémoire");
    display.registers.lcd(reg::forced_color(Screen::top)) = reg::forced | 0x33'2211U;
    check(std::ranges::count(display.picture(Screen::top), 0x11'2233U) == 400 * 240, "couleur imposée");
}

void fill_test() {
    const auto filled = [](std::uint32_t width, std::size_t size) {
        std::vector<std::uint8_t> memory(size);
        fill_memory(memory, 0x4433'2211U, width << 8U);
        return memory;
    };
    using Bytes = std::vector<std::uint8_t>;
    check(filled(0, 6) == Bytes{0x11, 0x22, 0x11, 0x22, 0x11, 0x22}, "motif de 16 bits");
    check(filled(1, 7) == Bytes{0x11, 0x22, 0x33, 0x11, 0x22, 0x33, 0x11}, "motif de 24 bits");
    check(filled(2, 9) == Bytes{0x11, 0x22, 0x33, 0x44, 0x11, 0x22, 0x33, 0x44, 0x11}, "motif de 32 bits");
    check(filled(2, 2) == Bytes{0x11, 0x22} && filled(2, 0).empty(), "plage plus courte que le motif");
}

} // namespace

int main() {
    formats_test();
    layout_test();
    wide_test();
    outside_test();
    fill_test();
    return 0;
}
