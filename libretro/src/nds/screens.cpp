#include "nds/screens.hpp"

#include <algorithm>
#include <cstddef>

namespace ravenemu::libretro {

namespace {

constexpr std::size_t screen_pixels = std::size_t{Screens::screen_width} * Screens::screen_height;

// Coordonnée du pointeur (-0x7FFF à 0x7FFF sur l'image) en point de l'image,
// de 0 à size - 1 : 0x10000 pas répartis également entre les points.
constexpr unsigned pointer_axis(int value, unsigned size) {
    const auto shifted = static_cast<std::uint64_t>(std::clamp(value, -0x7fff, 0x7fff) + 0x8000);
    return static_cast<unsigned>((shifted * size) >> 16U);
}
static_assert(pointer_axis(-0x7fff, 256) == 0 && pointer_axis(0x7fff, 256) == 255);
static_assert(pointer_axis(-0x8000, 384) == 0 && pointer_axis(0x8000, 384) == 383);
static_assert(pointer_axis(-1, 384) == 191 && pointer_axis(0, 384) == 192,
              "le milieu de l'image : première ligne de l'écran du bas");

} // namespace

unsigned Screens::width() const noexcept {
    return layout_ == ScreenLayout::left_right ? 2 * screen_width : screen_width;
}

unsigned Screens::height() const noexcept {
    return layout_ == ScreenLayout::top_bottom || layout_ == ScreenLayout::bottom_top ? 2 * screen_height : screen_height;
}

ScreenImage Screens::compose(const std::vector<std::uint32_t>& frame) {
    const auto* top = frame.data();
    const auto* bottom = frame.data() + screen_pixels;
    switch (layout_) {
    case ScreenLayout::top_bottom: return {top, width(), height()};
    case ScreenLayout::top_only: return {top, width(), height()};
    case ScreenLayout::bottom_only: return {bottom, width(), height()};
    case ScreenLayout::bottom_top:
        buffer_.resize(2 * screen_pixels);
        std::copy_n(bottom, screen_pixels, buffer_.begin());
        std::copy_n(top, screen_pixels, buffer_.begin() + static_cast<std::ptrdiff_t>(screen_pixels));
        break;
    case ScreenLayout::left_right:
        buffer_.resize(2 * screen_pixels);
        for (std::size_t line = 0; line < screen_height; ++line) {
            auto* row = buffer_.data() + line * 2 * screen_width;
            std::copy_n(top + line * screen_width, screen_width, row);
            std::copy_n(bottom + line * screen_width, screen_width, row + screen_width);
        }
        break;
    }
    return {buffer_.data(), width(), height()};
}

ScreenImage Screens::blank() {
    buffer_.assign(std::size_t{width()} * height(), 0xff00'0000U);
    return {buffer_.data(), width(), height()};
}

std::optional<TouchPoint> Screens::touch_point(int pointer_x, int pointer_y) const noexcept {
    const auto x = pointer_axis(pointer_x, width());
    const auto y = pointer_axis(pointer_y, height());
    switch (layout_) {
    case ScreenLayout::top_bottom:
        if (y >= screen_height) return TouchPoint{x, y - screen_height};
        break;
    case ScreenLayout::bottom_top:
        if (y < screen_height) return TouchPoint{x, y};
        break;
    case ScreenLayout::left_right:
        if (x >= screen_width) return TouchPoint{x - screen_width, y};
        break;
    case ScreenLayout::bottom_only: return TouchPoint{x, y};
    case ScreenLayout::top_only: break;
    }
    return std::nullopt;
}

} // namespace ravenemu::libretro
