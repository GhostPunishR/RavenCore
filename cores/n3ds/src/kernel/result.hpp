#pragma once

#include <cstdint>

// Codes de retour du système : niveau (bits 27-31), genre (21-26), module (10-17)
// et description (0-9). Un code négatif est une erreur.
namespace ravenemu::n3ds {

using Result = std::uint32_t;

namespace result {

enum class Level : std::uint32_t { success = 0, info = 1, status = 25, permanent = 27, usage = 28 };
enum class Summary : std::uint32_t {
    success = 0,
    nothing_happened = 1,
    out_of_resource = 3,
    not_found = 4,
    invalid_state = 5,
    not_supported = 6,
    invalid_argument = 7,
    wrong_argument = 8,
    canceled = 9,
    status_changed = 10,
    internal = 11,
};
enum class Module : std::uint32_t {
    common = 0,
    kernel = 1,
    os = 6,
    gsp = 10,
    fs = 17,
    hid = 19,
    cam = 20,
    srv = 25,
    soc = 28,
    am = 32,
    mic = 35,
    ac = 39,
    http = 40,
    dsp = 41,
    csnd = 45,
    ssl = 46,
    friends = 49,
    applet = 51,
    boss = 62,
    config = 64,
    cec = 66,
    ir = 67,
    uds = 68,
    news = 74,
    ro = 75,
    act = 83,
    nfc = 93,
};

[[nodiscard]] constexpr Result make(Level level, Summary summary, Module module, std::uint32_t description) noexcept {
    return static_cast<std::uint32_t>(level) << 27U | static_cast<std::uint32_t>(summary) << 21U |
           static_cast<std::uint32_t>(module) << 10U | description;
}
[[nodiscard]] constexpr bool failed(Result result) noexcept { return (result >> 31U) != 0; }

// Descriptions communes à tous les modules.
inline constexpr std::uint32_t timed_out = 0x3fe;
inline constexpr std::uint32_t out_of_range_value = 0x3fd;
inline constexpr std::uint32_t not_found_value = 0x3fa;
inline constexpr std::uint32_t already_initialized_value = 0x3f9;
inline constexpr std::uint32_t not_initialized_value = 0x3f8;
inline constexpr std::uint32_t invalid_handle_value = 0x3f7;
inline constexpr std::uint32_t invalid_address_value = 0x3f5;
inline constexpr std::uint32_t not_implemented_value = 0x3f4;
inline constexpr std::uint32_t out_of_memory_value = 0x3f3;
inline constexpr std::uint32_t misaligned_size_value = 0x3f2;
inline constexpr std::uint32_t misaligned_address_value = 0x3f1;
inline constexpr std::uint32_t no_data_value = 0x3ef;
inline constexpr std::uint32_t invalid_combination_value = 0x3ee;
inline constexpr std::uint32_t invalid_enum_value = 0x3ed;

inline constexpr Result success = 0;
inline constexpr Result timeout = make(Level::info, Summary::status_changed, Module::os, timed_out);
inline constexpr Result invalid_handle = make(Level::permanent, Summary::invalid_argument, Module::kernel, invalid_handle_value);
inline constexpr Result invalid_enum = make(Level::permanent, Summary::invalid_argument, Module::kernel, invalid_enum_value);
inline constexpr Result out_of_range = make(Level::permanent, Summary::invalid_argument, Module::kernel, out_of_range_value);
inline constexpr Result out_of_range_priority = make(Level::usage, Summary::invalid_argument, Module::os, out_of_range_value);
inline constexpr Result port_not_found = make(Level::permanent, Summary::not_found, Module::kernel, not_found_value);
inline constexpr Result not_mutex_owner = make(Level::permanent, Summary::invalid_argument, Module::kernel, 0x1f);
// Ce que le programme demande n'existe pas ici, faute de réseau ou d'appareil.
[[nodiscard]] constexpr Result nothing_there(Module module) noexcept {
    return make(Level::status, Summary::not_found, module, no_data_value);
}
inline constexpr Result misaligned_address = make(Level::usage, Summary::invalid_argument, Module::os, misaligned_address_value);
inline constexpr Result misaligned_size = make(Level::usage, Summary::invalid_argument, Module::os, misaligned_size_value);
inline constexpr Result invalid_combination = make(Level::usage, Summary::invalid_argument, Module::os, invalid_combination_value);
inline constexpr Result invalid_address = make(Level::usage, Summary::invalid_argument, Module::os, invalid_address_value);
inline constexpr Result invalid_address_state = make(Level::usage, Summary::invalid_state, Module::os, invalid_address_value);
inline constexpr Result out_of_memory = make(Level::permanent, Summary::out_of_resource, Module::kernel, out_of_memory_value);
inline constexpr Result out_of_handles = make(Level::permanent, Summary::out_of_resource, Module::kernel, 0x13);
inline constexpr Result too_many_threads = make(Level::status, Summary::out_of_resource, Module::os, 1);

static_assert(timeout == 0x0940'1bfe && invalid_handle == 0xd8e0'07f7 && invalid_enum == 0xd8e0'07ed);

} // namespace result
} // namespace ravenemu::n3ds
