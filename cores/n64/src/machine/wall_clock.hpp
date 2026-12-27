#pragma once

#include "machine/scheduler.hpp"

#include <chrono>
#include <cstdint>
#include <optional>

// L'heure du monde réel : celle que l'hôte donne, et qui avance ensuite avec la
// console. Les horloges à pile (cartouche, cartouche Game Boy, 64DD) la suivent.
namespace ravenemu::n64 {

// Secondes depuis le 1er janvier 1970, à l'heure du joueur.
using Seconds = std::int64_t;

struct DateTime {
    int year = 1970, month = 1, day = 1;
    int hour = 0, minute = 0, second = 0;
};

// Neuf mille ans de part et d'autre : assez pour toute date qu'un jeu peut
// écrire, et aucune somme ne déborde.
inline constexpr Seconds furthest_date = Seconds{9'000} * 366 * 86'400;

[[nodiscard]] inline DateTime to_date(Seconds seconds) noexcept {
    using namespace std::chrono;
    const auto days = floor<std::chrono::days>(std::chrono::seconds{seconds});
    const year_month_day date{sys_days{days}};
    const auto rest = static_cast<int>(seconds - duration_cast<std::chrono::seconds>(days).count());
    return {static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())), static_cast<int>(static_cast<unsigned>(date.day())),
            rest / 3600, rest / 60 % 60, rest % 60};
}
// Rien si cette date n'existe pas.
[[nodiscard]] inline std::optional<Seconds> to_seconds(const DateTime& date) noexcept {
    using namespace std::chrono;
    const year_month_day day{year{date.year}, month{static_cast<unsigned>(date.month)}, std::chrono::day{static_cast<unsigned>(date.day)}};
    if (!day.ok() || date.hour > 23 || date.minute > 59 || date.second > 59) return std::nullopt;
    return Seconds{sys_days{day}.time_since_epoch().count()} * 86'400 + date.hour * 3600 + date.minute * 60 + date.second;
}
// 0 le dimanche.
[[nodiscard]] inline unsigned weekday(Seconds seconds) noexcept {
    using namespace std::chrono;
    return std::chrono::weekday{sys_days{floor<days>(std::chrono::seconds{seconds})}}.c_encoding();
}

// Ces horloges comptent en décimal codé en binaire : un chiffre par quartet.
[[nodiscard]] constexpr std::uint8_t to_bcd(int value) noexcept { return static_cast<std::uint8_t>(((value / 10 % 10) << 4) | (value % 10)); }
[[nodiscard]] constexpr int from_bcd(unsigned value) noexcept { return static_cast<int>(((value >> 4U) & 15U) * 10U + (value & 15U)); }

class WallClock {
public:
    explicit WallClock(const Scheduler& scheduler) noexcept : scheduler_(scheduler) {}

    void set(Seconds seconds) noexcept {
        base_ = seconds;
        since_ = scheduler_.now;
    }
    [[nodiscard]] Seconds now() const noexcept { return base_ + static_cast<Seconds>((scheduler_.now - since_) / cpu_frequency); }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(base_, since_);
        archive.require(since_ <= scheduler_.now && base_ > -furthest_date && base_ < furthest_date);
    }

private:
    const Scheduler& scheduler_;
    Seconds base_ = 0;
    Cycles since_ = 0;
};

} // namespace ravenemu::n64
