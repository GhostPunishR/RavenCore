#include "ppu/image_transfer.hpp"
#include "ppu/pixel_format.hpp"
#include "ppu/tiling.hpp"

#include "check.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

/** Copies d'image du processeur graphique : ordre, sens, formats, réduction et lignes. */
namespace {

using namespace ravenemu::n3ds;
using ravenemu::testing::check;

constexpr std::uint32_t source = vram_begin + 0x1000;
constexpr std::uint32_t target = fcram_begin + 0x1000;
constexpr std::uint32_t dimensions(std::uint32_t width, std::uint32_t height) { return width | height << 16U; }

// Couleur qui ne se répète pas dans une image de 32 pixels de côté.
constexpr Color sample(std::uint32_t x, std::uint32_t y) {
    return {static_cast<std::uint8_t>(x * 8U), static_cast<std::uint8_t>(y * 8U), static_cast<std::uint8_t>(x ^ y), 200};
}

struct Images {
    PhysicalMemory memory;
    template <class Format, class Layout>
    void draw(std::uint32_t address, Layout layout, std::uint32_t width, std::uint32_t height) {
        for (std::uint32_t y = 0; y < height; ++y)
            for (std::uint32_t x = 0; x < width; ++x)
                Format::write(memory.range(address + layout.index(x, y) * Format::size, Format::size).data(), sample(x, y));
    }
    template <class Format, class Layout>
    Color read(std::uint32_t address, Layout layout, std::uint32_t x, std::uint32_t y) {
        return Format::read(memory.range(address + layout.index(x, y) * Format::size, Format::size).data());
    }
};

template <class Layout, class Expected>
bool matches(Images& images, Layout layout, std::uint32_t width, std::uint32_t height, Expected&& expected) {
    for (std::uint32_t y = 0; y < height; ++y)
        for (std::uint32_t x = 0; x < width; ++x)
            if (!(images.read<pixel::Rgba8>(target, layout, x, y) == expected(x, y))) return false;
    return true;
}

void order_test() {
    Images images;
    images.draw<pixel::Rgba8>(source, TiledLayout{32}, 32, 16);
    check(transfer_image(images.memory, {source, target, dimensions(32, 16), 0, 0}), "pavés vers lignes");
    check(matches(images, LinearLayout{32}, 32, 16, sample), "ordre des pavés");
    check(transfer_image(images.memory, {source, target, dimensions(32, 16), 0, 1}), "retournement");
    check(matches(images, LinearLayout{32}, 32, 16, [](auto x, auto y) { return sample(x, 15 - y); }), "retourné de haut en bas");

    images.draw<pixel::Rgba8>(source, LinearLayout{32}, 32, 16);
    check(transfer_image(images.memory, {source, target, dimensions(32, 16), 0, 2}), "lignes vers pavés");
    check(matches(images, TiledLayout{32}, 32, 16, sample), "ordre des lignes");
}

void large_block_test() {
    Images images;
    images.draw<pixel::Rgba8>(source, TiledLayout{64, true}, 64, 32);
    check(transfer_image(images.memory, {source, target, dimensions(64, 32), 0, 1U << 16U}), "pavés de 32");
    check(matches(images, LinearLayout{64}, 64, 32, sample), "ordre des pavés de 32");
}

void cropped_test() {
    // La source est plus large que l'image copiée.
    Images images;
    images.draw<pixel::Rgba8>(source, TiledLayout{32}, 32, 16);
    check(transfer_image(images.memory, {source, target, dimensions(16, 16), dimensions(32, 16), 4}), "source plus large");
    check(matches(images, LinearLayout{16}, 16, 16, sample), "image recadrée");
}

void reduction_test() {
    Images images;
    images.draw<pixel::Rgba8>(source, TiledLayout{32}, 32, 32);
    const auto average = [](std::uint32_t x, std::uint32_t y, std::uint32_t across, std::uint32_t down) {
        std::uint32_t red = 0, green = 0, blue = 0;
        for (std::uint32_t row = 0; row < down; ++row)
            for (std::uint32_t column = 0; column < across; ++column) {
                const auto color = sample(x * across + column, y * down + row);
                red += color.red;
                green += color.green;
                blue += color.blue;
            }
        const auto count = across * down;
        return Color{static_cast<std::uint8_t>(red / count), static_cast<std::uint8_t>(green / count), static_cast<std::uint8_t>(blue / count), 200};
    };
    check(transfer_image(images.memory, {source, target, dimensions(32, 32), 0, 1U << 24U}), "moitié de large");
    check(matches(images, LinearLayout{16}, 16, 32, [&](auto x, auto y) { return average(x, y, 2, 1); }), "moyenne de deux pixels");
    check(transfer_image(images.memory, {source, target, dimensions(32, 32), 0, 2U << 24U}), "quart");
    check(matches(images, LinearLayout{16}, 16, 16, [&](auto x, auto y) { return average(x, y, 2, 2); }), "moyenne de quatre pixels");
}

void format_test() {
    Images images;
    images.draw<pixel::Rgba8>(source, TiledLayout{32}, 32, 16);
    const auto converted = [&]<class Format>(std::uint32_t number, Format) {
        if (!transfer_image(images.memory, {source, target, dimensions(32, 16), 0, number << 12U})) return false;
        std::array<std::uint8_t, 4> bytes{};
        Format::write(bytes.data(), sample(21, 13));
        return images.read<Format>(target, LinearLayout{32}, 21, 13) == Format::read(bytes.data());
    };
    check(converted(1, pixel::Rgb8{}), "RGBA8 vers RGB8");
    check(converted(2, pixel::Rgb565{}), "RGBA8 vers RGB565");
    check(converted(3, pixel::Rgb5a1{}), "RGBA8 vers RGB5A1");
    check(converted(4, pixel::Rgba4{}), "RGBA8 vers RGBA4");
    // Le matériel n'élargit pas un pixel.
    check(!transfer_image(images.memory, {source, target, dimensions(32, 16), 0, 2U << 8U}), "RGB565 vers RGBA8 refusé");
    check(!transfer_image(images.memory, {source, target, dimensions(32, 16), 0, 1U << 8U | 2U << 12U}), "RGB8 vers RGB565 refusé");
}

void refusal_test() {
    PhysicalMemory memory;
    check(!transfer_image(memory, {vram_begin + vram_size - 64, target, dimensions(32, 16), 0, 0}), "source hors de la mémoire");
    check(!transfer_image(memory, {source, 0x1000'0000, dimensions(32, 16), 0, 0}), "destination hors de la mémoire");
    check(!transfer_image(memory, {source, target, 0, 0, 0}), "image vide");
    check(!transfer_image(memory, {source, target, dimensions(32, 16), dimensions(16, 16), 4}), "source plus étroite que l'image");
    check(!copy_texture(memory, {source, target, 0xffff'fff0, 1U << 16U | 1U, 1U << 16U | 1U}), "copie démesurée");
    check(!copy_texture(memory, {source, target, 64, 1U << 16U, 0}), "ligne vide");
    check(!copy_texture(memory, {source, target, 8, 0, 0}), "rien à copier");
}

void line_copy_test() {
    PhysicalMemory memory;
    const auto from = memory.range(source, 0x200);
    for (std::size_t index = 0; index < from.size(); ++index) from[index] = static_cast<std::uint8_t>(index * 7U + index / 256U);
    const auto to = memory.range(target, 0x200);

    check(copy_texture(memory, {source, target, 0x100, 0, 0}), "copie simple");
    check(std::ranges::equal(from.first(0x100), to.first(0x100)) && to[0x100] == 0, "octets copiés d'un bloc");

    // Deux lignes de 32 octets séparées de 16 deviennent quatre lignes de 16 séparées de 48.
    std::ranges::fill(to, std::uint8_t{0});
    check(copy_texture(memory, {source, target, 64, 1U << 16U | 2U, 3U << 16U | 1U}), "copie par lignes");
    bool same = true;
    for (std::uint32_t done = 0; done < 64; ++done) same = same && to[done / 16U * 64U + done % 16U] == from[done / 32U * 48U + done % 32U];
    check(same && to[16] == 0 && to[63] == 0, "lignes et sauts");
}

} // namespace

int main() {
    order_test();
    large_block_test();
    cropped_test();
    reduction_test();
    format_test();
    refusal_test();
    line_copy_test();
}
