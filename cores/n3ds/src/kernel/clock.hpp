#pragma once

#include "kernel/thread.hpp"

// Horloge du noyau : celle du processeur de la 3DS (libctru, os.h).
namespace ravenemu::n3ds {

inline constexpr std::uint64_t clock_frequency = 268'111'856;

// Durée donnée en nanosecondes par le programme ; négative, elle ne finit jamais.
[[nodiscard]] constexpr Ticks duration(std::int64_t nanoseconds) noexcept {
    if (nanoseconds < 0) return never;
    constexpr std::uint64_t second = 1'000'000'000;
    const auto value = static_cast<std::uint64_t>(nanoseconds);
    return value / second * clock_frequency + value % second * clock_frequency / second;
}
[[nodiscard]] constexpr Ticks after(Ticks now, Ticks delay) noexcept { return delay > never - now ? never : now + delay; }

} // namespace ravenemu::n3ds
