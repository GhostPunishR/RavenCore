#include "common/screen_layout.hpp"

#include <array>
#include <string_view>

namespace ravenemu::libretro {

namespace {

struct Layout {
    const char* value;
    const char* label;
    ScreenLayout layout;
};
constexpr std::array<Layout, 5> layouts{{
    {"top_bottom", "Haut, puis bas", ScreenLayout::top_bottom},
    {"left_right", "Côte à côte", ScreenLayout::left_right},
    {"bottom_top", "Bas, puis haut", ScreenLayout::bottom_top},
    {"top_only", "Écran du haut seul", ScreenLayout::top_only},
    {"bottom_only", "Écran du bas seul", ScreenLayout::bottom_only},
}};

} // namespace

std::vector<OptionChoice> screen_layout_choices() {
    std::vector<OptionChoice> choices;
    for (const auto& choice : layouts) choices.push_back({choice.value, choice.label});
    return choices;
}

ScreenLayout chosen_screen_layout(const char* key) {
    if (const char* value = option(key))
        for (const auto& choice : layouts)
            if (std::string_view{choice.value} == value) return choice.layout;
    return layouts.front().layout;
}

} // namespace ravenemu::libretro
