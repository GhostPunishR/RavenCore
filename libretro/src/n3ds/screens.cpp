#include "n3ds/screens.hpp"

#include <algorithm>
#include <cstddef>

namespace ravenemu::libretro {

namespace {

constexpr unsigned margin = (Screens::top_width - Screens::bottom_width) / 2;

} // namespace

unsigned Screens::width() const noexcept {
    switch (layout_) {
    case ScreenLayout::left_right: return max_width;
    case ScreenLayout::bottom_only: return bottom_width;
    default: return top_width;
    }
}

unsigned Screens::height() const noexcept {
    return layout_ == ScreenLayout::top_bottom || layout_ == ScreenLayout::bottom_top ? max_height : height_each;
}

std::optional<TouchPoint> Screens::top_corner() const noexcept {
    switch (layout_) {
    case ScreenLayout::bottom_only: return std::nullopt;
    case ScreenLayout::bottom_top: return TouchPoint{0, height_each};
    default: return TouchPoint{0, 0};
    }
}

std::optional<TouchPoint> Screens::bottom_corner() const noexcept {
    switch (layout_) {
    case ScreenLayout::top_bottom: return TouchPoint{margin, height_each};
    case ScreenLayout::left_right: return TouchPoint{top_width, 0};
    case ScreenLayout::bottom_top: return TouchPoint{margin, 0};
    case ScreenLayout::bottom_only: return TouchPoint{0, 0};
    case ScreenLayout::top_only: break;
    }
    return std::nullopt;
}

ScreenImage Screens::compose(std::span<const std::uint32_t> top, std::span<const std::uint32_t> bottom) {
    if (layout_ == ScreenLayout::top_only) return {top.data(), width(), height()};
    if (layout_ == ScreenLayout::bottom_only) return {bottom.data(), width(), height()};
    // Les marges restent noires.
    buffer_.assign(std::size_t{width()} * height(), 0U);
    const auto place = [&](std::span<const std::uint32_t> screen, unsigned screen_width, const TouchPoint& corner) {
        for (std::size_t line = 0; line < height_each; ++line)
            std::copy_n(screen.data() + line * screen_width, screen_width, buffer_.data() + (corner.y + line) * width() + corner.x);
    };
    place(top, top_width, *top_corner());
    place(bottom, bottom_width, *bottom_corner());
    return {buffer_.data(), width(), height()};
}

std::optional<TouchPoint> Screens::touch_point(int pointer_x, int pointer_y) const noexcept {
    const auto corner = bottom_corner();
    if (!corner) return std::nullopt;
    // Avant le coin, la différence devient très grande : hors de l'écran aussi.
    const auto x = pointer_axis(pointer_x, width()) - corner->x;
    const auto y = pointer_axis(pointer_y, height()) - corner->y;
    return x < bottom_width && y < height_each ? std::optional{TouchPoint{x, y}} : std::nullopt;
}

} // namespace ravenemu::libretro
