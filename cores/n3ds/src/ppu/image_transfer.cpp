#include "ppu/image_transfer.hpp"

#include "ppu/pixel_format.hpp"
#include "ppu/tiling.hpp"

#include <algorithm>
#include <span>

namespace ravenemu::n3ds {

namespace {

namespace flag {
constexpr std::uint32_t flip = 1U << 0U;
constexpr std::uint32_t to_tiled = 1U << 1U;
constexpr std::uint32_t source_width = 1U << 2U;
constexpr std::uint32_t tiled_to_tiled = 1U << 5U;
constexpr std::uint32_t large_blocks = 1U << 16U;
} // namespace flag

struct Image {
    std::span<std::uint8_t> source{};
    std::span<std::uint8_t> destination{};
    std::uint32_t width{};   // après réduction
    std::uint32_t height{};
    std::uint32_t across{};  // pixels de la source par pixel copié, dans chaque sens
    std::uint32_t down{};
    bool flip{};
};

template <class Source, class Destination, class From, class To>
void convert(const Image& image, From from, To to) {
    const auto count = image.across * image.down;
    for (std::uint32_t y = 0; y < image.height; ++y) {
        const auto row = image.flip ? image.height - 1U - y : y;
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const auto* first = &image.source[std::size_t{from.index(x * image.across, y * image.down)} * Source::size];
            auto color = Source::read(first);
            if (count > 1) {
                std::uint32_t red = 0, green = 0, blue = 0, alpha = 0;
                for (std::uint32_t part = 0; part < count; ++part) {
                    const auto place = from.index(x * image.across + part % image.across, y * image.down + part / image.across);
                    const auto pixel = Source::read(&image.source[std::size_t{place} * Source::size]);
                    red += pixel.red;
                    green += pixel.green;
                    blue += pixel.blue;
                    alpha += pixel.alpha;
                }
                color = {static_cast<std::uint8_t>(red / count), static_cast<std::uint8_t>(green / count),
                         static_cast<std::uint8_t>(blue / count), static_cast<std::uint8_t>(alpha / count)};
            }
            Destination::write(&image.destination[std::size_t{to.index(x, row)} * Destination::size], color);
        }
    }
}

// Le matériel se bloque sur les autres couples de formats.
template <class Source, class Destination>
constexpr bool allowed = Source::size == 4 || Source::size == Destination::size;

template <class Source, class Destination>
bool transfer(PhysicalMemory& memory, const ImageTransfer& request) {
    const auto width = request.size & 0xfff8U;
    const auto height = request.size >> 16U & 0xfff8U;
    const auto line = (request.flags & flag::source_width) != 0 ? request.source_size & 0xfff8U : width;
    const auto reduction = request.flags >> 24U & 3U;
    if (width == 0 || height == 0 || line < width || reduction == 3) return false;

    Image image{.across = reduction != 0 ? 2U : 1U, .down = reduction == 2 ? 2U : 1U, .flip = (request.flags & flag::flip) != 0};
    image.width = width / image.across;
    image.height = height / image.down;
    const bool from_linear = (request.flags & (flag::to_tiled | flag::tiled_to_tiled)) == flag::to_tiled;
    const bool to_tiled = (request.flags & (flag::to_tiled | flag::tiled_to_tiled)) != 0;
    const bool large = (request.flags & flag::large_blocks) != 0;
    // Un pavé entier est lu ou écrit : la réduction peut en laisser un incomplet.
    const auto block = large ? 31U : 7U;
    const auto whole = [&](std::uint32_t lines, bool tiled) { return tiled ? (lines + block) & ~block : lines; };
    const auto columns = whole(image.width, to_tiled);
    const auto source_columns = whole(line, !from_linear);
    const auto bytes = [](std::uint64_t pixels, std::uint32_t size) {
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(pixels * size, UINT32_MAX));
    };
    image.source = memory.range(request.source & ~15U, bytes(std::uint64_t{source_columns} * whole(height, !from_linear), Source::size));
    image.destination = memory.range(request.destination & ~15U, bytes(std::uint64_t{columns} * whole(image.height, to_tiled), Destination::size));
    if (image.source.empty() || image.destination.empty()) return false;

    if (from_linear) convert<Source, Destination>(image, LinearLayout{line}, TiledLayout{columns, large});
    else if (to_tiled) convert<Source, Destination>(image, TiledLayout{source_columns, large}, TiledLayout{columns, large});
    else convert<Source, Destination>(image, TiledLayout{source_columns, large}, LinearLayout{columns});
    return true;
}

} // namespace

bool transfer_image(PhysicalMemory& memory, const ImageTransfer& request) {
    return pixel::with_screen_format(request.flags >> 8U, [&]<class Source>(Source) {
        return pixel::with_screen_format(request.flags >> 12U, [&]<class Destination>(Destination) {
            if constexpr (allowed<Source, Destination>) return transfer<Source, Destination>(memory, request);
            else return false;
        });
    });
}

bool copy_texture(PhysicalMemory& memory, const TextureCopy& copy) {
    // Une ligne sans saut ne fait qu'un bloc avec la suivante.
    struct Side {
        std::uint32_t width, step;
    };
    const auto size = copy.size & ~15U;
    const auto side = [&](std::uint32_t line) -> Side {
        const auto width = (line & 0xffffU) * 16U;
        const auto gap = (line >> 16U) * 16U;
        return gap == 0 ? Side{size, size} : Side{width, width + gap};
    };
    const auto from = side(copy.source_line);
    const auto to = side(copy.destination_line);
    if (size == 0 || from.width == 0 || to.width == 0) return false;
    // Étendue de chaque côté, sans le saut qui suit la dernière ligne.
    const auto extent = [&](Side side) {
        const auto last = (size - 1U) / side.width;
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(std::uint64_t{last} * side.step + (size - last * side.width), UINT32_MAX));
    };
    const auto source = memory.range(copy.source & ~15U, extent(from));
    const auto destination = memory.range(copy.destination & ~15U, extent(to));
    if (source.empty() || destination.empty()) return false;
    for (std::uint32_t done = 0; done < size;) {
        const auto in = done % from.width;
        const auto out = done % to.width;
        const auto count = std::min({size - done, from.width - in, to.width - out});
        std::copy_n(source.begin() + static_cast<std::ptrdiff_t>(std::size_t{done / from.width} * from.step + in), count,
                    destination.begin() + static_cast<std::ptrdiff_t>(std::size_t{done / to.width} * to.step + out));
        done += count;
    }
    return true;
}

} // namespace ravenemu::n3ds
