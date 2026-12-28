#pragma once

#include "common/screen_layout.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Les deux écrans de la 3DS dans l'image donnée au frontend. Celui du bas, moins
// large, est centré sous l'autre, comme sur la console.
namespace ravenemu::libretro {

class Screens {
public:
    static constexpr unsigned top_width = 400, bottom_width = 320, height_each = 240;
    // Image la plus grande, toutes dispositions confondues.
    static constexpr unsigned max_width = top_width + bottom_width, max_height = 2 * height_each;

    void set_layout(ScreenLayout layout) noexcept { layout_ = layout; }
    [[nodiscard]] ScreenLayout layout() const noexcept { return layout_; }
    [[nodiscard]] unsigned width() const noexcept;
    [[nodiscard]] unsigned height() const noexcept;
    // L'image rendue reste valable jusqu'à l'appel suivant.
    [[nodiscard]] ScreenImage compose(std::span<const std::uint32_t> top, std::span<const std::uint32_t> bottom);
    // Point de l'écran du bas sous le pointeur ; rien s'il est ailleurs.
    [[nodiscard]] std::optional<TouchPoint> touch_point(int pointer_x, int pointer_y) const noexcept;

private:
    // Coin en haut à gauche d'un écran dans l'image ; rien s'il n'est pas montré.
    [[nodiscard]] std::optional<TouchPoint> top_corner() const noexcept;
    [[nodiscard]] std::optional<TouchPoint> bottom_corner() const noexcept;

    ScreenLayout layout_{ScreenLayout::top_bottom};
    std::vector<std::uint32_t> buffer_;
};

} // namespace ravenemu::libretro
