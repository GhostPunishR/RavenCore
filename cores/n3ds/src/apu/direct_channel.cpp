#include "apu/direct_channel.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::int32_t high = 0x7fff;

constexpr std::uint32_t samples(std::uint32_t bytes, DirectChannel::Encoding encoding) noexcept {
    switch (encoding) {
    case DirectChannel::Encoding::pcm16: return bytes / 2U;
    case DirectChannel::Encoding::adpcm: return bytes * 2U;
    default: return bytes;
    }
}

} // namespace

void DirectChannel::set_period(std::uint32_t period) noexcept { period_ = std::max(period, direct_shortest_period); }

void DirectChannel::start(unsigned number) noexcept {
    // Les créneaux sont sur les canaux 8 à 13 et le bruit sur 14 et 15.
    generator_ = number >= 8 && number < 14 ? Generator::square : number == 14 || number == 15 ? Generator::noise : Generator::none;
    noise_ = high;
    state_ = first_state;
    enter(first);
    previous_ = sample_ = 0;
    ticks_ = 0;
    active_ = true;
}

void DirectChannel::stop() noexcept {
    active_ = false;
    previous_ = sample_ = 0;
}

void DirectChannel::enter(const Block& block) noexcept {
    current_ = block;
    position_ = 0;
}

std::int32_t DirectChannel::read(PhysicalMemory& memory) noexcept {
    const auto offset = encoding == Encoding::pcm16 ? position_ * 2U : encoding == Encoding::adpcm ? position_ / 2U : position_;
    const auto bytes = memory.range(current_.address + offset, encoding == Encoding::pcm16 ? 2 : 1);
    if (bytes.empty()) return 0;
    switch (encoding) {
    case Encoding::pcm8: return static_cast<std::int8_t>(bytes[0]) * 256;
    case Encoding::pcm16: return static_cast<std::int16_t>(bytes[0] | bytes[1] << 8U);
    default: ravenemu::ima::decode(state_, position_ % 2U != 0 ? bytes[0] >> 4U : bytes[0] & 15U); return state_.pcm;
    }
}

// Le créneau dure trente-deux échantillons, d'abord bas ; le dernier rapport n'a pas de
// partie haute. Le bruit est celui du DS.
std::int32_t DirectChannel::generate() noexcept {
    if (generator_ == Generator::none) return 0;
    if (generator_ == Generator::square) {
        const auto low = duty == 7 ? 32U : (7U - duty) * 4U;
        return position_ % 32U < low ? -high : high;
    }
    const bool carry = (noise_ & 1U) != 0;
    noise_ = static_cast<std::uint16_t>(noise_ >> 1U ^ (carry ? 0x6000U : 0U));
    return carry ? -high : high;
}

void DirectChannel::step(PhysicalMemory& memory) noexcept {
    previous_ = sample_;
    if (encoding == Encoding::generated) {
        sample_ = generate();
        ++position_;
        return;
    }
    // Sans répétition réglée, le son continue sans tenir compte de la taille.
    if (repeat != Repeat::manual && position_ >= samples(current_.size, encoding)) {
        if (repeat == Repeat::once || samples(loop.size, encoding) == 0) {
            active_ = false;
            if (!holds) sample_ = 0;
            return;
        }
        if (reloads_state) state_ = loop_state;
        enter(loop);
    }
    sample_ = read(memory);
    ++position_;
}

std::int32_t DirectChannel::next(PhysicalMemory& memory) noexcept {
    if (!active_) return sample_;
    const auto part = static_cast<std::int32_t>(ticks_);
    const auto length = static_cast<std::int32_t>(period_);
    const auto result = interpolates ? previous_ + static_cast<std::int32_t>(std::int64_t{sample_ - previous_} * std::min(part, length) / length) : sample_;
    ticks_ += direct_ticks_per_sample;
    while (ticks_ >= period_ && active_) {
        ticks_ -= period_;
        step(memory);
    }
    return result;
}

} // namespace ravenemu::n3ds
