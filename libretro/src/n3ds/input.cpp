#include "n3ds/input.hpp"

#include "common/frontend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ravenemu::libretro::n3ds_input {

namespace {

using ravenemu::n3ds::Controls;
namespace button = ravenemu::n3ds::button;

struct Key {
    unsigned id;
    std::uint32_t button;
    const char* name;
};
constexpr std::array<Key, 14> keys{{
    {RETRO_DEVICE_ID_JOYPAD_UP, button::up, "D-Pad Up"},
    {RETRO_DEVICE_ID_JOYPAD_DOWN, button::down, "D-Pad Down"},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, button::left, "D-Pad Left"},
    {RETRO_DEVICE_ID_JOYPAD_RIGHT, button::right, "D-Pad Right"},
    {RETRO_DEVICE_ID_JOYPAD_A, button::a, "A"},
    {RETRO_DEVICE_ID_JOYPAD_B, button::b, "B"},
    {RETRO_DEVICE_ID_JOYPAD_X, button::x, "X"},
    {RETRO_DEVICE_ID_JOYPAD_Y, button::y, "Y"},
    {RETRO_DEVICE_ID_JOYPAD_L, button::l, "L"},
    {RETRO_DEVICE_ID_JOYPAD_R, button::r, "R"},
    {RETRO_DEVICE_ID_JOYPAD_L2, button::zl, "ZL (Circle Pad Pro)"},
    {RETRO_DEVICE_ID_JOYPAD_R2, button::zr, "ZR (Circle Pad Pro)"},
    {RETRO_DEVICE_ID_JOYPAD_START, button::start, "Start"},
    {RETRO_DEVICE_ID_JOYPAD_SELECT, button::select, "Select"},
}};

// Une croix ne s'appuie pas des deux côtés à la fois.
std::uint32_t without_opposites(std::uint32_t buttons) noexcept {
    for (const auto pair : {button::up | button::down, button::left | button::right})
        if ((buttons & pair) == pair) buttons &= ~pair;
    return buttons;
}

// Un stick de la console s'arrête sur un cercle : une manette qui va jusqu'aux coins
// d'un carré est ramenée dessus. Le frontend compte vers le bas.
void read_stick(unsigned stick, std::int16_t& right, std::int16_t& up) {
    constexpr float range = 0x7fff;
    const auto axis = [stick](unsigned id) { return static_cast<float>(input_cb(0, RETRO_DEVICE_ANALOG, stick, id)) / range; };
    const auto x = axis(RETRO_DEVICE_ID_ANALOG_X), y = -axis(RETRO_DEVICE_ID_ANALOG_Y);
    const auto scale = static_cast<float>(Controls::stick_range) / std::max(1.0F, std::hypot(x, y));
    right = static_cast<std::int16_t>(x * scale);
    up = static_cast<std::int16_t>(y * scale);
}

} // namespace

void announce() {
    std::vector<retro_input_descriptor> descriptors;
    for (const auto& key : keys) descriptors.push_back({0, RETRO_DEVICE_JOYPAD, 0, key.id, key.name});
    descriptors.push_back({0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Circle Pad X"});
    descriptors.push_back({0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Circle Pad Y"});
    descriptors.push_back({0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Circle Pad Pro X"});
    descriptors.push_back({0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Circle Pad Pro Y"});
    descriptors.push_back({0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X, "Touch X"});
    descriptors.push_back({0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y, "Touch Y"});
    descriptors.push_back({0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED, "Touch"});
    descriptors.push_back({0, 0, 0, 0, nullptr});
    env_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descriptors.data());
}

Controls read(const Screens& screens) {
    Controls controls;
    if (!input_cb) return controls;
    for (const auto& key : keys)
        if (input_cb(0, RETRO_DEVICE_JOYPAD, 0, key.id) != 0) controls.buttons |= key.button;
    controls.buttons = without_opposites(controls.buttons);
    read_stick(RETRO_DEVICE_INDEX_ANALOG_LEFT, controls.stick_x, controls.stick_y);
    read_stick(RETRO_DEVICE_INDEX_ANALOG_RIGHT, controls.second_stick_x, controls.second_stick_y);
    if (input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) == 0) return controls;
    const auto point = screens.touch_point(input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X),
                                           input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y));
    if (!point) return controls;
    controls.touched = true;
    controls.touch_x = static_cast<std::uint16_t>(point->x);
    controls.touch_y = static_cast<std::uint16_t>(point->y);
    return controls;
}

} // namespace ravenemu::libretro::n3ds_input
