#include "apu/capture_unit.hpp"

#include "apu/direct_channel.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

void CaptureUnit::set_period(std::uint32_t period) noexcept { period_ = std::max(period, direct_shortest_period); }

void CaptureUnit::start() noexcept {
    active_ = true;
    ticks_ = position_ = 0;
}

void CaptureUnit::record(PhysicalMemory& memory, std::int16_t sample) noexcept {
    if (!active_) return;
    const auto end = size == 0 ? 4U : size;
    const std::uint32_t unit = eight_bits ? 1 : 2;
    for (ticks_ += direct_ticks_per_sample; ticks_ >= period_; ticks_ -= period_) {
        const auto bytes = memory.range(address + position_, unit);
        if (!bytes.empty()) {
            bytes[0] = static_cast<std::uint8_t>(eight_bits ? sample >> 8U : sample);
            if (!eight_bits) bytes[1] = static_cast<std::uint8_t>(sample >> 8U);
        }
        position_ += unit;
        if (position_ < end) continue;
        position_ = 0;
        if (!repeats) return stop();
    }
}

} // namespace ravenemu::n3ds
