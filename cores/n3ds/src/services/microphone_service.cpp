#include "services/microphone_service.hpp"

#include "apu/voice.hpp"
#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t position_size = 4;

} // namespace

void MicrophoneService::write(std::uint32_t offset, std::span<const std::uint8_t> bytes) {
    while (!bytes.empty()) {
        const auto inside = offset % page_size;
        const auto part = std::min<std::size_t>(bytes.size(), page_size - inside);
        const auto place = kernel_.memory.physical().range(memory_->pages[offset / page_size] + inside, static_cast<std::uint32_t>(part));
        std::copy_n(bytes.begin(), part, place.begin());
        offset += static_cast<std::uint32_t>(part);
        bytes = bytes.subspan(part);
    }
}

bool MicrophoneService::start(const Request& request) {
    const auto encoding = request.word(1), rate = request.word(2), offset = request.word(3), size = request.word(4);
    if (!memory_ || encoding > 3 || rate > 3) return false;
    const auto room = size_ - position_size;
    const auto unit = sample_size(static_cast<Encoding>(encoding));
    if (offset > room || size > room - offset || size == 0 || (offset | size) % unit != 0) return false;
    encoding_ = static_cast<Encoding>(encoding);
    begin_ = position_ = offset;
    end_ = offset + size;
    divider_ = rate + 1;  // 32 728,5 Hz, puis la moitié, le tiers et le quart
    remainder_ = 0;
    loops_ = (request.word(5) & 0xffU) != 0;
    recording_ = true;
    return true;
}

void MicrophoneService::record() {
    if (!recording_) return;
    std::array<std::uint8_t, samples_per_sound_frame * 2> silence{};
    if (encoding_ == Encoding::unsigned_8) silence.fill(0x80);
    if (encoding_ == Encoding::unsigned_16)
        for (std::size_t index = 1; index < silence.size(); index += 2) silence[index] = 0x80;
    remainder_ += samples_per_sound_frame;
    auto count = remainder_ / divider_ * sample_size(encoding_);
    remainder_ %= divider_;
    while (count != 0 && recording_) {
        const auto part = std::min(count, end_ - position_);
        write(position_, std::span{silence}.first(part));
        position_ += part;
        count -= part;
        if (position_ != end_) break;
        kernel_.signal(*full_);
        if (loops_)
            position_ = begin_;
        else
            recording_ = false;
    }
    std::array<std::uint8_t, position_size> bytes{};
    std::memcpy(bytes.data(), &position_, bytes.size());
    write(size_ - position_size, bytes);
}

void MicrophoneService::handle(Request& request) {
    constexpr auto refused =
        result::make(result::Level::permanent, result::Summary::invalid_argument, result::Module::mic, result::invalid_combination_value);
    const auto answer = [&request](std::uint32_t value) {
        request.reply(result::success, 2);
        request.set(2, value);
    };
    switch (request.command()) {
    case 0x1: {  // MapSharedMem
        const auto block = request.object<MemoryBlock>(3);
        const auto size = request.word(1);
        if (!block || size < page_size || size % 4 != 0 || (size + page_size - 1) / page_size > block->pages.size())
            return request.reply(refused);
        memory_ = block;
        size_ = size;
        return request.reply(result::success);
    }
    case 0x2:  // UnmapSharedMem
        recording_ = false;
        memory_.reset();
        return request.reply(result::success);
    case 0x3: return request.reply(start(request) ? result::success : refused);  // StartSampling
    case 0x4:                                                                    // AdjustSampling
        if (request.word(1) > 3) return request.reply(refused);
        divider_ = request.word(1) + 1;
        return request.reply(result::success);
    case 0x5:  // StopSampling
        recording_ = false;
        return request.reply(result::success);
    case 0x6: return answer(recording_);  // IsSampling
    case 0x7:                             // GetEventHandle
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {full_});
    case 0x8:  // SetGain
        gain_ = request.word(1) & 0xffU;
        return request.reply(result::success);
    case 0x9: return answer(gain_);  // GetGain
    case 0xa:                        // SetPower
        powered_ = (request.word(1) & 0xffU) != 0;
        return request.reply(result::success);
    case 0xb: return answer(powered_);  // GetPower
    case 0xd:                           // SetClamp
        clamped_ = (request.word(1) & 0xffU) != 0;
        return request.reply(result::success);
    case 0xe: return answer(clamped_);                  // GetClamp
    case 0xf: return request.reply(result::success);    // SetAllowShellClosed : la console reste ouverte
    default: return request.unsupported("mic:u");
    }
}

} // namespace ravenemu::n3ds
