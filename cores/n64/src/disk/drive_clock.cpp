#include "disk/drive_clock.hpp"

namespace ravenemu::n64 {
namespace {

constexpr int first_year = 1996;

std::uint16_t pair(int high, int low) noexcept { return static_cast<std::uint16_t>((to_bcd(high) << 8U) | to_bcd(low)); }
constexpr int high_number(std::uint16_t value) noexcept { return from_bcd(value >> 8U); }
constexpr int low_number(std::uint16_t value) noexcept { return from_bcd(value & 0xFFU); }

} // namespace

std::uint16_t DriveClock::read_minute_second() noexcept {
    read_ = clock_.now() + offset_;
    const auto date = to_date(read_);
    return pair(date.minute, date.second);
}
std::uint16_t DriveClock::read_day_hour() const noexcept {
    const auto date = to_date(read_);
    return pair(date.day, date.hour);
}
std::uint16_t DriveClock::read_year_month() const noexcept {
    const auto date = to_date(read_);
    return pair(date.year % 100, date.month);
}

void DriveClock::write_minute_second(std::uint16_t value) noexcept {
    const int year = high_number(year_month_) + 1900;
    const auto seconds = to_seconds({.year = year < first_year ? year + 100 : year,
                                     .month = low_number(year_month_),
                                     .day = high_number(day_hour_),
                                     .hour = low_number(day_hour_),
                                     .minute = high_number(value),
                                     .second = low_number(value)});
    if (seconds) offset_ = *seconds - clock_.now();
}

} // namespace ravenemu::n64
