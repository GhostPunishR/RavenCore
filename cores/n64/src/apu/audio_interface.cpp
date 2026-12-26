#include "apu/audio_interface.hpp"

#include <utility>

namespace ravenemu::n64 {

std::uint32_t AudioInterface::read(std::uint32_t address) const noexcept {
    if ((address & 0x1CU) != 0x0CU) return remaining(); // seul STATUS se relit
    std::uint32_t status = 0x01100000;                  // bits toujours levés
    if (queued_ == 2) status |= 0x80000001U;
    if (queued_ != 0) status |= 0x40000000U;
    if (enabled_) status |= 0x02000000U;
    return status;
}

void AudioInterface::write(std::uint32_t address, std::uint32_t value) noexcept {
    switch (address & 0x1CU) {
    case 0x00: address_ = value & 0x00FFFFF8U; break;
    case 0x04: queue(value & 0x0003FFF8U); break;
    case 0x08: enabled_ = (value & 1U) != 0; break;
    case 0x0C: interrupts_.clear(RcpInterrupt::audio); break;
    case 0x10: rate_divider_ = value & 0x3FFFU; break;
    case 0x14: bit_rate_ = value & 0x0FU; break;
    default: break;
    }
}

void AudioInterface::queue(std::uint32_t length) {
    if (length == 0 || queued_ == buffers_.size()) return;
    buffers_[queued_] = {address_, length};
    ++queued_;
    if (queued_ == 1) play();
}

void AudioInterface::play() {
    const auto& buffer = buffers_[0];
    const std::uint32_t frames = buffer.length / 4U;
    buffer_duration_ = static_cast<Cycles>(frames) * (rate_divider_ + 1U) * cpu_frequency / video_clock_;
    buffer_end_ = scheduler_.now + buffer_duration_;
    scheduler_.at(Event::audio_buffer, buffer_end_);
    interrupts_.raise(RcpInterrupt::audio);
    if (!enabled_) return;
    if (samples_.size() > maximum_samples) samples_.clear();
    samples_.reserve(samples_.size() + frames * std::size_t{2});
    for (std::uint32_t offset = 0; offset < buffer.length; offset += 2) {
        samples_.push_back(static_cast<std::int16_t>(rdram_.read<std::uint16_t>(buffer.address + offset)));
    }
}

void AudioInterface::finish_buffer() {
    buffers_[0] = buffers_[1];
    --queued_;
    if (queued_ != 0) play();
}

std::uint32_t AudioInterface::remaining() const noexcept {
    if (queued_ == 0 || scheduler_.now >= buffer_end_) return 0;
    const auto left = (buffer_end_ - scheduler_.now) * buffers_[0].length / buffer_duration_;
    return static_cast<std::uint32_t>(left) & 0x0003FFF8U;
}

std::vector<std::int16_t> AudioInterface::take_samples() { return std::exchange(samples_, {}); }

} // namespace ravenemu::n64
