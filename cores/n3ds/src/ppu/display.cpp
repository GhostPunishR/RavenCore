#include "ppu/display.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t color(std::uint32_t red, std::uint32_t green, std::uint32_t blue) noexcept {
    return red << 16U | green << 8U | blue;
}
// Élargit une composante à huit bits en répétant ses bits de poids fort.
constexpr std::uint32_t from5(std::uint32_t value) noexcept { return (value & 31U) << 3U | (value & 31U) >> 2U; }
constexpr std::uint32_t from6(std::uint32_t value) noexcept { return (value & 63U) << 2U | (value & 63U) >> 4U; }
constexpr std::uint32_t from4(std::uint32_t value) noexcept { return (value & 15U) * 17U; }

struct Rgba8 {
    static constexpr std::uint32_t size = 4;
    static std::uint32_t read(const std::uint8_t* pixel) noexcept { return color(pixel[3], pixel[2], pixel[1]); }
};
struct Rgb8 {
    static constexpr std::uint32_t size = 3;
    static std::uint32_t read(const std::uint8_t* pixel) noexcept { return color(pixel[2], pixel[1], pixel[0]); }
};
struct Rgb565 {
    static constexpr std::uint32_t size = 2;
    static std::uint32_t read(const std::uint8_t* pixel) noexcept {
        const auto value = pixel[0] | std::uint32_t{pixel[1]} << 8U;
        return color(from5(value >> 11U), from6(value >> 5U), from5(value));
    }
};
struct Rgb5a1 {
    static constexpr std::uint32_t size = 2;
    static std::uint32_t read(const std::uint8_t* pixel) noexcept {
        const auto value = pixel[0] | std::uint32_t{pixel[1]} << 8U;
        return color(from5(value >> 11U), from5(value >> 6U), from5(value >> 1U));
    }
};
struct Rgba4 {
    static constexpr std::uint32_t size = 2;
    static std::uint32_t read(const std::uint8_t* pixel) noexcept {
        const auto value = pixel[0] | std::uint32_t{pixel[1]} << 8U;
        return color(from4(value >> 12U), from4(value >> 8U), from4(value >> 4U));
    }
};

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
                const auto pixel = Format::read(&column[(screen_height - 1U - y) * Format::size]);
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
        std::ranges::fill(output, color(forced & 0xffU, forced >> 8U & 0xffU, forced >> 16U & 0xffU));
        return;
    }
    const auto begin = reg::begin(screen);
    const auto second = (registers.gpu(begin + reg::select) & 1U) != 0;
    const auto format = registers.gpu(begin + reg::format);
    const Picture picture{memory, registers.gpu(begin + (second ? reg::left_1 : reg::left_0)),
                          registers.gpu(begin + reg::stride), screen == Screen::top && (format & 0x60U) == 0};
    const auto width = screen_width(screen);
    switch (format & 7U) {
    case 0: return draw<Rgba8>(picture, width, output);
    case 1: return draw<Rgb8>(picture, width, output);
    case 2: return draw<Rgb565>(picture, width, output);
    case 3: return draw<Rgb5a1>(picture, width, output);
    default: return draw<Rgba4>(picture, width, output);
    }
}

} // namespace ravenemu::n3ds
