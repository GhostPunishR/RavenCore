#pragma once

#include <cstdint>

// État d'une manette, tel qu'elle le renvoie sur sa ligne série.
namespace ravenemu::n64 {

enum class Button : std::uint16_t {
    a = 0x8000,
    b = 0x4000,
    z = 0x2000,
    start = 0x1000,
    up = 0x0800,
    down = 0x0400,
    left = 0x0200,
    right = 0x0100,
    l = 0x0020,
    r = 0x0010,
    c_up = 0x0008,
    c_down = 0x0004,
    c_left = 0x0002,
    c_right = 0x0001,
};

struct ControllerState {
    bool connected = false;
    std::uint16_t buttons = 0; // somme de Button
    std::int8_t stick_x = 0;   // -80 à 80 sur une manette d'origine
    std::int8_t stick_y = 0;   // positif vers le haut

    void press(Button button) noexcept { buttons = static_cast<std::uint16_t>(buttons | static_cast<std::uint16_t>(button)); }
    void release(Button button) noexcept { buttons = static_cast<std::uint16_t>(buttons & ~static_cast<std::uint16_t>(button)); }
};

} // namespace ravenemu::n64
