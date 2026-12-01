#include "nds/screens.hpp"

#include "check.hpp"

#include <cstdint>
#include <initializer_list>
#include <vector>

// Disposition des écrans de RavenNDS (src/nds/screens.cpp) : l'image composée
// et le pointeur ramené à l'écran du bas, pour chaque disposition.
namespace {

using namespace ravenemu::libretro;
using ravenemu::testing::check;

constexpr unsigned w = Screens::screen_width, h = Screens::screen_height;

// Écran du haut : 0x100000 + indice du point ; écran du bas : 0x200000 + indice.
std::vector<std::uint32_t> frame() {
    std::vector<std::uint32_t> pixels(2 * w * h);
    for (unsigned index = 0; index < w * h; ++index) {
        pixels[index] = 0x100000U + index;
        pixels[w * h + index] = 0x200000U + index;
    }
    return pixels;
}

// Le milieu du point `pixel` d'une image de `size` points, en coordonnées du pointeur.
int at(unsigned pixel, unsigned size) {
    return static_cast<int>(((2 * pixel + 1) * 0x10000U) / (2 * size)) - 0x8000;
}

bool touches(const Screens& screens, unsigned x, unsigned y, unsigned bottom_x, unsigned bottom_y) {
    const auto point = screens.touch_point(at(x, screens.width()), at(y, screens.height()));
    return point && point->x == bottom_x && point->y == bottom_y;
}
bool misses(const Screens& screens, unsigned x, unsigned y) {
    return !screens.touch_point(at(x, screens.width()), at(y, screens.height()));
}

void composition_test() {
    const auto pixels = frame();
    Screens screens;
    auto image = screens.compose(pixels);
    check(image.width == w && image.height == 2 * h && image.pixels == pixels.data(), "haut puis bas : l'image de la machine, sans copie");
    screens.set_layout(ScreenLayout::bottom_top);
    image = screens.compose(pixels);
    check(image.width == w && image.height == 2 * h && image.pixels[0] == 0x200000U && image.pixels[w * h] == 0x100000U &&
              image.pixels[2 * w * h - 1] == 0x100000U + w * h - 1,
          "bas puis haut : écrans échangés");
    screens.set_layout(ScreenLayout::left_right);
    image = screens.compose(pixels);
    check(image.width == 2 * w && image.height == h && image.pixels[0] == 0x100000U && image.pixels[w] == 0x200000U &&
              image.pixels[2 * w] == 0x100000U + w && image.pixels[2 * w * h - 1] == 0x200000U + w * h - 1,
          "côte à côte : chaque ligne, le haut puis le bas");
    screens.set_layout(ScreenLayout::top_only);
    image = screens.compose(pixels);
    check(image.width == w && image.height == h && image.pixels == pixels.data(), "écran du haut seul");
    screens.set_layout(ScreenLayout::bottom_only);
    image = screens.compose(pixels);
    check(image.width == w && image.height == h && image.pixels == pixels.data() + w * h, "écran du bas seul");
}

void touch_test() {
    Screens screens;
    check(touches(screens, 0, h, 0, 0) && touches(screens, w - 1, 2 * h - 1, w - 1, h - 1) && misses(screens, 100, h - 1),
          "haut puis bas : la moitié inférieure");
    screens.set_layout(ScreenLayout::bottom_top);
    check(touches(screens, 5, 0, 5, 0) && touches(screens, w - 1, h - 1, w - 1, h - 1) && misses(screens, 5, h),
          "bas puis haut : la moitié supérieure");
    screens.set_layout(ScreenLayout::left_right);
    check(touches(screens, w, 0, 0, 0) && touches(screens, 2 * w - 1, h - 1, w - 1, h - 1) && misses(screens, w - 1, 10),
          "côte à côte : la moitié droite");
    screens.set_layout(ScreenLayout::top_only);
    check(misses(screens, 0, 0) && misses(screens, w - 1, h - 1), "écran du haut seul : pas de tactile");
    screens.set_layout(ScreenLayout::bottom_only);
    check(touches(screens, 0, 0, 0, 0) && touches(screens, w - 1, h - 1, w - 1, h - 1), "écran du bas seul : partout");
    check(screens.touch_point(-0x8000, 0x7fff)->x == 0 && screens.touch_point(0x7fff, 0x7fff)->x == w - 1,
          "pointeur aux bords : borné à l'image");
}

} // namespace

int main() {
    composition_test();
    touch_test();
    return 0;
}
