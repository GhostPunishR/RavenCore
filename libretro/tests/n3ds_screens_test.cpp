#include "n3ds/screens.hpp"

#include "check.hpp"

#include <cstdint>
#include <vector>

// Disposition des écrans de Raven3DS (src/n3ds/screens.cpp) : l'image composée et
// le pointeur ramené à l'écran du bas, pour chaque disposition.
namespace {

using namespace ravenemu::libretro;
using ravenemu::testing::check;

constexpr unsigned h = Screens::height_each;

// Point n° i d'un écran : `base` + i. Aucun n'est noir.
std::vector<std::uint32_t> screen(std::uint32_t base, unsigned width) {
    std::vector<std::uint32_t> pixels(std::size_t{width} * h);
    for (std::uint32_t index = 0; index < pixels.size(); ++index) pixels[index] = base + index;
    return pixels;
}
const auto top = screen(0x10'0000, 400), bottom = screen(0x20'0000, 320);

// Le milieu du point `pixel` d'une image de `size` points, en coordonnées du pointeur.
int at(unsigned pixel, unsigned size) { return static_cast<int>(((2 * pixel + 1) * 0x10000U) / (2 * size)) - 0x8000; }

struct Place {
    unsigned x, y;
};

// Écrans montrés à ces places, noir ailleurs, et stylet sur tout l'écran du bas et lui seul.
void layout_test(ScreenLayout layout, unsigned width, unsigned height, const Place* top_place, const Place* bottom_place, const char* what) {
    Screens screens;
    screens.set_layout(layout);
    const auto image = screens.compose(top, bottom);
    check(image.width == width && image.height == height && screens.width() == width && screens.height() == height, what);
    const auto inside = [](const Place* place, unsigned x, unsigned y, unsigned screen_width) {
        return place && x - place->x < screen_width && y - place->y < h;
    };
    bool pixels = true, touches = true;
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x) {
            std::uint32_t expected = 0;
            if (inside(top_place, x, y, 400)) expected = 0x10'0000 + (y - top_place->y) * 400 + x - top_place->x;
            const auto on_bottom = inside(bottom_place, x, y, 320);
            if (on_bottom) expected = 0x20'0000 + (y - bottom_place->y) * 320 + x - bottom_place->x;
            pixels = pixels && image.pixels[y * width + x] == expected;
            const auto point = screens.touch_point(at(x, width), at(y, height));
            touches = touches && point.has_value() == on_bottom &&
                      (!point || (point->x == x - bottom_place->x && point->y == y - bottom_place->y));
        }
    check(pixels && touches, what);
}

} // namespace

int main() {
    const Place corner{0, 0}, below{0, 240}, centered_below{40, 240}, centered{40, 0}, beside{400, 0};
    layout_test(ScreenLayout::top_bottom, 400, 480, &corner, &centered_below, "haut puis bas");
    layout_test(ScreenLayout::bottom_top, 400, 480, &below, &centered, "bas puis haut");
    layout_test(ScreenLayout::left_right, 720, 240, &corner, &beside, "côte à côte");
    layout_test(ScreenLayout::top_only, 400, 240, &corner, nullptr, "haut seul");
    layout_test(ScreenLayout::bottom_only, 320, 240, nullptr, &corner, "bas seul");
}
