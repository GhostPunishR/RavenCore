#pragma once

#include <ctime>

// L'heure de l'appareil, dans son fuseau : celle des horloges à pile.
namespace ravenemu::libretro {

// Rien que des zéros si l'appareil ne la connaît pas.
[[nodiscard]] inline std::tm local_time() noexcept {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    if (localtime_s(&local, &now) != 0) return {};
#else
    if (!localtime_r(&now, &local)) return {};
#endif
    return local;
}

} // namespace ravenemu::libretro
