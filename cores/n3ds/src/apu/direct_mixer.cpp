#include "apu/direct_mixer.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace ravenemu::n3ds {

namespace {

std::int16_t bounded(std::int64_t value) noexcept {
    using Limits = std::numeric_limits<std::int16_t>;
    return static_cast<std::int16_t>(std::clamp<std::int64_t>(value, Limits::min(), Limits::max()));
}

} // namespace

void DirectMixer::reset() noexcept {
    channels = {};
    captures = {};
}

void DirectMixer::mix_into(std::span<StereoSample> frame) noexcept {
    // Un canal arrêté peut encore tenir son dernier échantillon.
    std::array<DirectChannel*, 32> heard{};
    std::size_t count = 0;
    for (auto& channel : channels)
        if (channel.active() || channel.holds) heard[count++] = &channel;
    if (count == 0 && std::ranges::none_of(captures, &CaptureUnit::active)) return;

    for (auto& output : frame) {
        std::int64_t left = 0, right = 0, captured_left = 0, captured_right = 0;
        for (std::size_t index = 0; index < count; ++index) {
            auto& channel = *heard[index];
            const std::int64_t sample = channel.next(memory_);
            left += sample * channel.volume.left;
            right += sample * channel.volume.right;
            captured_left += sample * channel.capture_volume.left;
            captured_right += sample * channel.capture_volume.right;
        }
        output.left = bounded(output.left + left / direct_loudest);
        output.right = bounded(output.right + right / direct_loudest);
        captures[0].record(memory_, bounded(captured_left / direct_loudest));
        captures[1].record(memory_, bounded(captured_right / direct_loudest));
    }
}

} // namespace ravenemu::n3ds
