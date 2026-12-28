#include "apu/sample_queue.hpp"

#include <algorithm>
#include <limits>

namespace ravenemu::n3ds {

namespace {

constexpr std::size_t largest_queue = 64;

// Les numéros tournent sur 16 bits.
bool after(std::uint16_t id, std::uint16_t other) noexcept { return static_cast<std::int16_t>(id - other) > 0; }

std::int16_t sample8(std::uint8_t value) noexcept { return static_cast<std::int16_t>(static_cast<std::int8_t>(value) * 256); }
std::int16_t sample16(std::span<const std::uint8_t> bytes, std::size_t index) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(bytes[index * 2] | bytes[index * 2 + 1] << 8U));
}

} // namespace

void SampleQueue::set_format(std::uint16_t format) {
    stereo_ = (format & 3U) == 2;
    encoding_ = static_cast<Encoding>(std::min((format >> 2U) & 3U, 2U));
    // Le tampon en cours se relit dans ce format : ses octets ne sont plus les mêmes.
    if (empty()) return;
    input_ = bytes(current_);
    if (input_.empty()) advance();
}

void SampleQueue::clear() noexcept {
    waiting_.clear();
    input_ = {};
    position_ = 0;
    current_id_ = last_id_ = 0;
    ++moves_;
}

void SampleQueue::start(const SampleBuffer& buffer) {
    std::erase_if(waiting_, [&](const SampleBuffer& waiting) { return !after(waiting.id, buffer.id); });
    waiting_.push_front(buffer);
    advance();
}

void SampleQueue::add(const SampleBuffer& buffer) {
    if (waiting_.size() == largest_queue) return;
    const auto place = std::ranges::find_if(waiting_, [&](const SampleBuffer& waiting) { return after(waiting.id, buffer.id); });
    waiting_.insert(place, buffer);
    if (empty()) advance();
}

std::span<const std::uint8_t> SampleQueue::bytes(const SampleBuffer& buffer) const {
    const auto channels = stereo_ ? 2U : 1U;
    const auto samples = std::uint64_t{buffer.count} * channels;
    const auto size = encoding_ == Encoding::adpcm ? AdpcmDecoder::bytes(samples) : encoding_ == Encoding::pcm16 ? samples * 2 : samples;
    if (size > std::numeric_limits<std::uint32_t>::max()) return {};
    return memory_->range(buffer.address, static_cast<std::uint32_t>(size));
}

void SampleQueue::advance() {
    if (current_id_ != 0) last_id_ = current_id_;
    current_id_ = 0;
    position_ = 0;
    ++moves_;
    input_ = {};
    while (input_.empty() && !waiting_.empty()) {
        current_ = waiting_.front();
        waiting_.pop_front();
        input_ = bytes(current_);
        if (input_.empty()) last_id_ = current_.id;
    }
    if (input_.empty()) return;
    current_id_ = current_.id;
    if (current_.history) decoder_.set_history(*current_.history);
}

StereoSample SampleQueue::decode(std::uint32_t index) {
    if (encoding_ == Encoding::adpcm) {
        const auto value = decoder_.next(input_, index);
        return {value, value};
    }
    const auto left = std::size_t{index} * (stereo_ ? 2 : 1);
    const auto right = left + (stereo_ ? 1 : 0);
    if (encoding_ == Encoding::pcm8) return {sample8(input_[left]), sample8(input_[right])};
    return {sample16(input_, left), sample16(input_, right)};
}

std::optional<StereoSample> SampleQueue::next() {
    if (empty()) return std::nullopt;
    const auto sample = decode(position_);
    if (++position_ < current_.count) return sample;
    if (current_.looping) {
        position_ = 0;
        if (current_.history) decoder_.set_history(*current_.history);
    } else {
        advance();
    }
    return sample;
}

} // namespace ravenemu::n3ds
