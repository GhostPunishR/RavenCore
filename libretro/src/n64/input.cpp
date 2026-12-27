#include "n64/input.hpp"

#include "common/frontend.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace ravenemu::libretro {

namespace {

namespace n64 = ravenemu::n64;
using n64::Button;

// Les boutons de la manette N64 sur un RetroPad. A et B gardent leur place, en
// bas et à gauche ; les C sont sur le stick droit, et sur les boutons qui
// restent.
struct Key { unsigned id; Button button; const char* name; };
constexpr std::array<Key, 14> keys{{
    {RETRO_DEVICE_ID_JOYPAD_UP, Button::up, "D-Pad Up"},
    {RETRO_DEVICE_ID_JOYPAD_DOWN, Button::down, "D-Pad Down"},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, Button::left, "D-Pad Left"},
    {RETRO_DEVICE_ID_JOYPAD_RIGHT, Button::right, "D-Pad Right"},
    {RETRO_DEVICE_ID_JOYPAD_B, Button::a, "A"},
    {RETRO_DEVICE_ID_JOYPAD_Y, Button::b, "B"},
    {RETRO_DEVICE_ID_JOYPAD_START, Button::start, "Start"},
    {RETRO_DEVICE_ID_JOYPAD_L2, Button::z, "Z"},
    {RETRO_DEVICE_ID_JOYPAD_L, Button::l, "L"},
    {RETRO_DEVICE_ID_JOYPAD_R, Button::r, "R"},
    {RETRO_DEVICE_ID_JOYPAD_A, Button::c_down, "C-Down"},
    {RETRO_DEVICE_ID_JOYPAD_X, Button::c_left, "C-Left"},
    {RETRO_DEVICE_ID_JOYPAD_R2, Button::c_right, "C-Right"},
    {RETRO_DEVICE_ID_JOYPAD_SELECT, Button::c_up, "C-Up"},
}};

// Le bouton de l'appareil GameShark, qui n'est pas sur la manette.
constexpr unsigned gameshark_key = RETRO_DEVICE_ID_JOYPAD_L3;

// Un manche d'origine va jusqu'à 80 environ ; un jeu réglé pour lui réagirait
// mal à 127.
constexpr int stick_range = 80;
constexpr int analog_range = 0x7FFF;
// Le stick droit appuie sur un bouton C au-delà de sa mi-course.
constexpr int c_threshold = analog_range / 2;

std::int8_t stick(int value) noexcept {
    const int bounded = std::clamp(value, -analog_range, analog_range);
    return static_cast<std::int8_t>(bounded * stick_range / analog_range);
}

n64::ControllerState read_pad(unsigned port) {
    const auto analog = [port](unsigned index, unsigned id) { return static_cast<int>(input_cb(port, RETRO_DEVICE_ANALOG, index, id)); };
    n64::ControllerState state{.connected = true};
    for (const auto& key : keys) {
        if (input_cb(port, RETRO_DEVICE_JOYPAD, 0, key.id) != 0) state.press(key.button);
    }
    // Le frontend compte vers le bas, la console vers le haut.
    state.stick_x = stick(analog(RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X));
    state.stick_y = stick(-analog(RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y));
    const int across = analog(RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X);
    const int down = analog(RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y);
    if (across < -c_threshold) state.press(Button::c_left);
    if (across > c_threshold) state.press(Button::c_right);
    if (down < -c_threshold) state.press(Button::c_up);
    if (down > c_threshold) state.press(Button::c_down);
    // Une croix ne s'appuie pas des deux côtés à la fois.
    const auto release_opposites = [&state](Button one, Button other) {
        const auto both = static_cast<std::uint16_t>(static_cast<std::uint16_t>(one) | static_cast<std::uint16_t>(other));
        if ((state.buttons & both) != both) return;
        state.release(one);
        state.release(other);
    };
    release_opposites(Button::up, Button::down);
    release_opposites(Button::left, Button::right);
    return state;
}

} // namespace

void N64Controllers::announce(bool voice) {
    std::vector<retro_input_descriptor> descriptors;
    for (unsigned port = 0; port < count; ++port) {
        for (const auto& key : keys) descriptors.push_back({port, RETRO_DEVICE_JOYPAD, 0, key.id, key.name});
        const auto add_stick = [&](unsigned index, const char* across, const char* along) {
            descriptors.push_back({port, RETRO_DEVICE_ANALOG, index, RETRO_DEVICE_ID_ANALOG_X, across});
            descriptors.push_back({port, RETRO_DEVICE_ANALOG, index, RETRO_DEVICE_ID_ANALOG_Y, along});
        };
        add_stick(RETRO_DEVICE_INDEX_ANALOG_LEFT, "Control Stick X", "Control Stick Y");
        add_stick(RETRO_DEVICE_INDEX_ANALOG_RIGHT, "C-Left / C-Right", "C-Up / C-Down");
    }
    descriptors.push_back({0, RETRO_DEVICE_JOYPAD, 0, gameshark_key, "GameShark"});
    if (voice) descriptors.push_back({0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3, "Micro : choisir un mot (avec la croix)"});
    descriptors.push_back({0, 0, 0, 0, nullptr});
    env_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descriptors.data());

    static const std::array<retro_controller_description, 2> devices{{{"Manette Nintendo 64", RETRO_DEVICE_JOYPAD}, {"Rien", RETRO_DEVICE_NONE}}};
    static const std::array<retro_controller_info, count + 1> ports{{
        {devices.data(), devices.size()}, {devices.data(), devices.size()}, {devices.data(), devices.size()}, {devices.data(), devices.size()}, {nullptr, 0},
    }};
    env_cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, const_cast<retro_controller_info*>(ports.data()));

    retro_rumble_interface rumble{};
    rumble_cb_ = env_cb(RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE, &rumble) ? rumble.set_rumble_state : nullptr;
}

void N64Controllers::connect(std::size_t port, bool connected) noexcept {
    if (port < count) connected_[port] = connected;
}

void N64Controllers::read(n64::Machine& machine, bool without_pad) const {
    for (unsigned port = 0; port < count; ++port) {
        auto state = connected_[port] && input_cb ? read_pad(port) : n64::ControllerState{.connected = connected_[port]};
        if (port == 0 && without_pad) {
            for (const auto button : {Button::up, Button::down, Button::left, Button::right}) state.release(button);
        }
        machine.set_controller(port, state);
    }
}

bool N64Controllers::gameshark_button() const { return input_cb && input_cb(0, RETRO_DEVICE_JOYPAD, 0, gameshark_key) != 0; }

void N64Controllers::rumble(const n64::Machine& machine) {
    for (std::size_t port = 0; port < count; ++port) set_rumble(port, machine.rumbling(port));
}

void N64Controllers::stop_rumble() {
    for (std::size_t port = 0; port < count; ++port) set_rumble(port, false);
}

void N64Controllers::set_rumble(std::size_t port, bool active) {
    if (active == rumbling_[port]) return;
    rumbling_[port] = active;
    if (rumble_cb_) rumble_cb_(static_cast<unsigned>(port), RETRO_RUMBLE_STRONG, active ? 0xFFFF : 0);
}

} // namespace ravenemu::libretro
