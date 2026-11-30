#include "gameboy/sensors.hpp"

#include "gameboy/options.hpp"

#include <cmath>
#include <string>

namespace ravenemu::libretro {

// Lux to 0..255 on a log scale, from a bright room (1000 lx: 0) to direct sun
// (100 000 lx: 255); an overcast sky, around 10 000 lx, gives half. Like the
// real cartridge, Boktai wants daylight.
int light_from_lux(float lux) {
    constexpr double room = 1'000.0, sun = 100'000.0;
    if (!(lux > room)) return 0;
    const double share =
        (std::log10(static_cast<double>(lux)) - std::log10(room)) / (std::log10(sun) - std::log10(room));
    return std::clamp(static_cast<int>(std::lround(share * 255.0)), 0, 255);
}

// Turns on the device sensors the cartridge needs, and off the others: a
// sensor left on drains the battery.
void switch_device_sensors(DeviceSensors wanted) {
    const auto set = [](bool& on, bool want, retro_sensor_action enable, retro_sensor_action disable) {
        if (on == want) return;
        auto* call = sensor_interface.set_sensor_state;
        if (want) on = call && sensor_interface.get_sensor_input && call(0, enable, 60);
        else {
            if (call) call(0, disable, 0);
            on = false;
        }
    };
    set(device_sensors.accelerometer, wanted.accelerometer, RETRO_SENSOR_ACCELEROMETER_ENABLE,
        RETRO_SENSOR_ACCELEROMETER_DISABLE);
    set(device_sensors.gyroscope, wanted.gyroscope, RETRO_SENSOR_GYROSCOPE_ENABLE, RETRO_SENSOR_GYROSCOPE_DISABLE);
    set(device_sensors.illuminance, wanted.illuminance, RETRO_SENSOR_ILLUMINANCE_ENABLE,
        RETRO_SENSOR_ILLUMINANCE_DISABLE);
}
void update_device_sensors() {
    const auto sensors = core ? players.front().sensors : ravenemu::CartridgeSensors{};
    const bool motion = core && !option_is(RAVENEMU_OPTION("device_sensors"), "disabled");
    DeviceSensors wanted{motion && sensors.tilt, motion && sensors.rotation, false};
#if defined(RAVENEMU_LIBRETRO_GBA)
    wanted.illuminance = core && sensors.solar && option_is("ravenemu_gba_solar_light", "sensor");
    const bool light_was_on = device_sensors.illuminance;
#endif
    switch_device_sensors(wanted);
#if defined(RAVENEMU_LIBRETRO_GBA)
    if (wanted.illuminance && !device_sensors.illuminance && !light_was_on)
        show_message(std::string(name) + " : pas de capteur de lumière, soleil à 50 %");
#endif
}
// The device's tilt, from its accelerometer.
Tilt device_tilt() {
    const auto read = sensor_interface.get_sensor_input;
    const float x = read(0, RETRO_SENSOR_ACCELEROMETER_X);
    const float y = read(0, RETRO_SENSOR_ACCELEROMETER_Y);
    const float z = read(0, RETRO_SENSOR_ACCELEROMETER_Z);
    // At rest, gravity alone measures 1 g, or 9.8 in m/s²: a running norm
    // above 3 gives those units away. A zero reading (no event yet) is skipped.
    const float norm = std::sqrt(x * x + y * y + z * z);
    if (norm > 0.0f)
        acceleration_norm = acceleration_norm > 0.0f ? acceleration_norm + (norm - acceleration_norm) / 32.0f : norm;
    const float to_g = acceleration_norm > 3.0f ? 1.0f / 9.80665f : 1.0f;
    return tilt_from_acceleration(x * to_g, y * to_g);
}

} // namespace ravenemu::libretro
