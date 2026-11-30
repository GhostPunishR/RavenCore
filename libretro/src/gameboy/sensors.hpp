#pragma once

#include "gameboy/adapter.hpp"

#include <algorithm>

// Capteurs des cartouches (inclinaison, rotation, lumière) : stick gauche et
// capteurs de l'appareil.
namespace ravenemu::libretro {

// Cartridge tilt in the C API's units: -32768..32767 per axis for -1 g..1 g,
// x positive when the console's right side goes down, y when its top edge
// moves away from the player. A full stick deflection is a 1 g tilt: stick
// right lowers the right side, stick up (negative Y) moves the top away.
struct Tilt { int x; int y; };
constexpr int clamp_axis(int value) { return std::clamp(value, -32768, 32767); }
constexpr Tilt tilt_from_stick(int stick_x, int stick_y) { return {stick_x, clamp_axis(-stick_y)}; }
// MBC7 accelerometer (Kirby Tilt 'n' Tumble, Command Master): 0x81D0 at rest,
// about 0x70 per g. Signs follow accelerometer physics with the sensor's X
// axis to the cartridge's right and Y to its top: tilting right lowers X,
// tilting the top away lowers Y. Not yet checked in game: flip the signs here
// if it plays mirrored.
constexpr int mbc7_units_per_g = 0x70;
constexpr int mbc7_axis(int tilt) { return -tilt * mbc7_units_per_g / 0x7fff; }
static_assert(mbc7_axis(tilt_from_stick(0, 0).x) == 0 && mbc7_axis(tilt_from_stick(0, 0).y) == 0);
static_assert(mbc7_axis(tilt_from_stick(0x7fff, 0).x) == -mbc7_units_per_g);
static_assert(mbc7_axis(tilt_from_stick(-0x8000, 0).x) == mbc7_units_per_g);
static_assert(mbc7_axis(tilt_from_stick(0, -0x8000).y) == -mbc7_units_per_g);
static_assert(mbc7_axis(tilt_from_stick(0, 0x7fff).y) == mbc7_units_per_g);

// The device's own sensors (a phone, a gamepad that has them), added to the
// stick. Libretro gives the acceleration in g along the displayed screen's
// axes (x to the right, y up), gravity included; the gyroscope in rad/s,
// positive counterclockwise; the light in lux. Same conversions as RavenEmu
// Android: a device lying flat is not tilted.
inline retro_sensor_interface sensor_interface{};
struct DeviceSensors { bool accelerometer, gyroscope, illuminance; };
inline DeviceSensors device_sensors{};
// Running norm of the acceleration: some older frontends give it in m/s².
inline float acceleration_norm = 0.0f;

// -1..1 to -32768..32767, rounded; NaN gives 0.
constexpr int to_axis(float unit) {
    if (!(unit == unit)) return 0;
    const float scaled = unit * 32768.0f;
    if (scaled >= 32767.0f) return 32767;
    if (scaled <= -32768.0f) return -32768;
    return static_cast<int>(scaled + (scaled < 0.0f ? -0.5f : 0.5f));
}
// A side going down reads negative, the cartridge counts it positive.
constexpr Tilt tilt_from_acceleration(float x_in_g, float y_in_g) { return {to_axis(-x_in_g), to_axis(-y_in_g)}; }
// Half a turn per second is the gyroscope's full scale; the cartridge counts
// clockwise.
constexpr float full_rotation = 3.14159265f;
constexpr int rotation_from_gyroscope(float z) { return to_axis(-z / full_rotation); }
static_assert(tilt_from_acceleration(-0.5f, 0.25f).x == 16384 && tilt_from_acceleration(-0.5f, 0.25f).y == -8192);
static_assert(tilt_from_acceleration(0.0f, -2.0f).y == 32767 && tilt_from_acceleration(0.0f, 2.0f).y == -32768);
static_assert(rotation_from_gyroscope(-full_rotation) == 32767 && rotation_from_gyroscope(full_rotation / 2) == -16384);

// Lux to 0..255, on a log scale (sensors.cpp).
int light_from_lux(float lux);
void switch_device_sensors(DeviceSensors wanted);
void update_device_sensors();
Tilt device_tilt();

} // namespace ravenemu::libretro
