#include "ppu/display.hpp"

#include "ppu/pixel_format.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t screen_color(Color color) noexcept {
    return std::uint32_t{color.red} << 16U | std::uint32_t{color.green} << 8U | color.blue;
}

constexpr std::uint32_t mix(std::uint32_t left, std::uint32_t right) noexcept {
    return (left & right) + (((left ^ right) & 0xfe'fefeU) >> 1U);
}

struct Picture {
    PhysicalMemory& memory;
    std::uint32_t address;
    std::uint32_t stride;
    bool wide;  // 800 colonnes : deux par pixel de l'écran
};

template <class Format>
void draw(const Picture& picture, std::uint32_t width, std::span<std::uint32_t> output) {
    const auto columns = picture.wide ? 2U : 1U;
    for (std::uint32_t x = 0; x < width; ++x)
        for (std::uint32_t part = 0; part < columns; ++part) {
            const auto address = picture.address + (x * columns + part) * picture.stride;
            const auto column = picture.memory.range(address, screen_height * Format::size);
            if (column.empty()) continue;
            for (std::uint32_t y = 0; y < screen_height; ++y) {
                const auto pixel = screen_color(Format::read(&column[(screen_height - 1U - y) * Format::size]));
                auto& shown = output[y * width + x];
                shown = part == 0 ? pixel : mix(shown, pixel);
            }
        }
}

} // namespace

void read_screen(PhysicalMemory& memory, const VideoRegisters& registers, Screen screen, std::span<std::uint32_t> output) {
    namespace reg = display_register;
    std::ranges::fill(output, 0U);
    if (const auto forced = registers.lcd(reg::forced_color(screen)); (forced & reg::forced) != 0) {
        std::ranges::fill(output, screen_color(color_of(forced)));
        return;
    }
    const auto begin = reg::begin(screen);
    const auto second = (registers.gpu(begin + reg::select) & 1U) != 0;
    const auto format = registers.gpu(begin + reg::format);
    const Picture picture{memory, registers.gpu(begin + (second ? reg::left_1 : reg::left_0)),
                          registers.gpu(begin + reg::stride), screen == Screen::top && (format & 0x60U) == 0};
    const auto width = screen_width(screen);
    pixel::with_screen_format(format, [&]<class Format>(Format) { draw<Format>(picture, width, output); });
}

} // namespace ravenemu::n3ds
