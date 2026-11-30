#include "gameboy/input.hpp"

#include "gameboy/options.hpp"
#include "gameboy/sensors.hpp"

#include <array>
#include <initializer_list>

namespace ravenemu::libretro {

namespace {

struct Key { unsigned id; ravenemu::Button button; };
constexpr std::array<Key, 10> keys{{
    {RETRO_DEVICE_ID_JOYPAD_UP, ravenemu::Button::up},
    {RETRO_DEVICE_ID_JOYPAD_DOWN, ravenemu::Button::down},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, ravenemu::Button::left},
    {RETRO_DEVICE_ID_JOYPAD_RIGHT, ravenemu::Button::right},
    {RETRO_DEVICE_ID_JOYPAD_A, ravenemu::Button::a},
    {RETRO_DEVICE_ID_JOYPAD_B, ravenemu::Button::b},
    {RETRO_DEVICE_ID_JOYPAD_START, ravenemu::Button::start},
    {RETRO_DEVICE_ID_JOYPAD_SELECT, ravenemu::Button::select},
    {RETRO_DEVICE_ID_JOYPAD_L, ravenemu::Button::l},
    {RETRO_DEVICE_ID_JOYPAD_R, ravenemu::Button::r}
}};

} // namespace

void update_rumble() {
    if (!rumble_cb) return;
    for (std::size_t port = 0; port < players.size(); ++port) {
        auto& player = players[port];
        const bool active = player.core->rumble_active();
        if (active == player.rumble_on) continue;
        player.rumble_on = active;
        rumble_cb(static_cast<unsigned>(port), RETRO_RUMBLE_STRONG, active ? 0xffff : 0);
    }
}
void set_input_descriptors() {
    std::vector<retro_input_descriptor> descriptors;
    for (unsigned port = 0; port < players.size(); ++port) {
        const auto& sensors = players[port].sensors;
        const std::initializer_list<retro_input_descriptor> pad{
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "D-Pad Left"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "D-Pad Up"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "D-Pad Down"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Select"},
            {port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start"},
        };
        descriptors.insert(descriptors.end(), pad);
#if defined(RAVENEMU_LIBRETRO_GBA)
        descriptors.push_back({port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "L"});
        descriptors.push_back({port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "R"});
#endif
        if (sensors.tilt) {
            descriptors.push_back({port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
                                   RETRO_DEVICE_ID_ANALOG_X, "Tilt Left/Right"});
            descriptors.push_back({port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
                                   RETRO_DEVICE_ID_ANALOG_Y, "Tilt Forward/Back"});
        }
        if (sensors.rotation) {
            descriptors.push_back({port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
                                   RETRO_DEVICE_ID_ANALOG_X, "Rotate (gyro sensor)"});
        }
    }
    descriptors.push_back({0, 0, 0, 0, nullptr});
    env_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descriptors.data());
}
// The buttons and left stick of the controller on `port`, and for player 1
// the device's sensors, handed to the player's console.
void read_controller(Player& player, unsigned port) {
    auto& console = *player.core;
    if (input_cb) {
        std::array<bool, keys.size()> held{};
        for (std::size_t index = 0; index < keys.size(); ++index)
            held[index] = input_cb(port, RETRO_DEVICE_JOYPAD, 0, keys[index].id) != 0;
        // keys commence par haut, bas, gauche, droite.
        if (!opposing_allowed) {
            if (held[0] && held[1]) held[0] = held[1] = false;
            if (held[2] && held[3]) held[2] = held[3] = false;
        }
        for (std::size_t index = 0; index < keys.size(); ++index) console.set_button(keys[index].button, held[index]);
    }
    const auto& sensors = player.sensors;
    const bool device = port == 0;
    if (sensors.tilt || sensors.rotation) {
        int stick_x = 0, stick_y = 0;
        if (input_cb) {
            stick_x = input_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X);
            stick_y = input_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y);
        }
        // Stick right: clockwise rotation, or the right side down.
        auto tilt = tilt_from_stick(stick_x, stick_y);
        int rotation = stick_x;
        if (device && device_sensors.accelerometer) {
            const auto measured = device_tilt();
            tilt = {clamp_axis(tilt.x + measured.x), clamp_axis(tilt.y + measured.y)};
        }
        if (device && device_sensors.gyroscope)
            rotation = clamp_axis(rotation + rotation_from_gyroscope(
                                                 sensor_interface.get_sensor_input(0, RETRO_SENSOR_GYROSCOPE_Z)));
#if defined(RAVENEMU_LIBRETRO_GBA)
        if (sensors.rotation) console.set_rotation_speed(rotation);
        if (sensors.tilt) console.set_gba_tilt(tilt.x, tilt.y);
#else
        console.set_game_boy_acceleration(mbc7_axis(tilt.x), mbc7_axis(tilt.y));
#endif
    }
#if defined(RAVENEMU_LIBRETRO_GBA)
    if (device && device_sensors.illuminance)
        console.set_solar_light(light_from_lux(sensor_interface.get_sensor_input(0, RETRO_SENSOR_ILLUMINANCE)));
#endif
}

} // namespace ravenemu::libretro
