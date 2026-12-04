#pragma once

#include <cstdint>
#include <optional>
#include <vector>

// Les deux écrans du DS dans l'image donnée au frontend, selon la disposition
// choisie, et le pointeur du frontend ramené à l'écran du bas.
namespace ravenemu::libretro {

enum class ScreenLayout { top_bottom, left_right, bottom_top, top_only, bottom_only };

struct ScreenImage {
    const std::uint32_t* pixels;
    unsigned width;
    unsigned height;
};
struct TouchPoint {
    unsigned x;
    unsigned y;
};

class Screens {
public:
    static constexpr unsigned screen_width = 256, screen_height = 192;
    // Image la plus grande, toutes dispositions confondues.
    static constexpr unsigned max_width = 2 * screen_width, max_height = 2 * screen_height;

    void set_layout(ScreenLayout layout) noexcept { layout_ = layout; }
    [[nodiscard]] ScreenLayout layout() const noexcept { return layout_; }
    [[nodiscard]] unsigned width() const noexcept;
    [[nodiscard]] unsigned height() const noexcept;
    // `frame` : l'écran du haut, puis celui du bas, en lignes de 256 points.
    // L'image rendue reste valable jusqu'à l'appel suivant.
    [[nodiscard]] ScreenImage compose(const std::vector<std::uint32_t>& frame);
    // Les écrans éteints : une image noire, à la taille de la disposition.
    [[nodiscard]] ScreenImage blank();
    // Point de l'écran du bas sous le pointeur (coordonnées du frontend, de
    // -0x7FFF à 0x7FFF sur l'image) ; rien s'il est ailleurs.
    [[nodiscard]] std::optional<TouchPoint> touch_point(int pointer_x, int pointer_y) const noexcept;

private:
    ScreenLayout layout_{ScreenLayout::top_bottom};
    std::vector<std::uint32_t> buffer_;
};

} // namespace ravenemu::libretro
