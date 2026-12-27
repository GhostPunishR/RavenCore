#include "apu/audio_output.hpp"

#include <algorithm>
#include <utility>

namespace ravenemu::n64 {
namespace {

// Entre deux échantillons de sortie, 1953,125 cycles : 15 625 huitièmes.
constexpr std::uint64_t steps_per_cycle = 8;
constexpr std::uint64_t steps_per_sample = cpu_frequency * steps_per_cycle / AudioOutput::rate;
static_assert(steps_per_sample * AudioOutput::rate == cpu_frequency * steps_per_cycle);

constexpr unsigned fraction_bits = 15;

// Courbe de Catmull-Rom, de `b` à `c` quand `at` va de 0 à 1.
std::int16_t interpolate(std::int64_t a, std::int64_t b, std::int64_t c, std::int64_t d, std::int64_t at) noexcept {
    std::int64_t value = 3 * (b - c) + d - a;
    value = 2 * a - 5 * b + 4 * c - d + ((value * at) >> fraction_bits);
    value = c - a + ((value * at) >> fraction_bits);
    value = b + ((value * at) >> (fraction_bits + 1U));
    return static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -32768, 32767));
}

} // namespace

std::uint64_t AudioOutput::index_at(Cycles date) noexcept { return (date * steps_per_cycle + steps_per_sample - 1U) / steps_per_sample; }

void AudioOutput::start(Cycles date, Cycles end, std::uint32_t period, std::vector<Frame> frames) {
    advance(date);
    // Après un silence, rien ne se raccorde au tampon d'avant.
    std::array<Frame, 3> last{};
    if (date == end_) {
        for (std::size_t i = 0; i < last.size(); ++i) last[i] = neighbour(frames_.size() + i, last.size());
    }
    history_ = last;
    start_ = date;
    end_ = end;
    period_ = period;
    frames_ = std::move(frames);
}

void AudioOutput::advance(Cycles date) {
    const auto target = index_at(date);
    if (samples_.size() > maximum_waiting * 2U) samples_.clear();
    if (target > produced_ + maximum_waiting) produced_ = target - maximum_waiting;
    if (target > produced_) produce(target);
}

void AudioOutput::produce(std::uint64_t last) {
    // `advance` borne ce qu'il demande : le compte tient dans un size_t de 32 bits.
    samples_.reserve(samples_.size() + static_cast<std::size_t>(last - produced_) * 2U);
    const auto first_played = index_at(start_);
    const auto last_played = frames_.empty() ? first_played : index_at(end_);
    const auto silence = [this](std::uint64_t until) {
        if (until <= produced_) return;
        samples_.resize(samples_.size() + static_cast<std::size_t>(until - produced_) * 2U);
        produced_ = until;
    };
    silence(std::min(last, first_played));

    // Position dans le tampon, en échantillons d'origine : un quotient, et un
    // reste sur `whole`, avancés d'un pas constant.
    const std::uint64_t whole = cpu_frequency * steps_per_cycle * period_;
    const std::uint64_t step = steps_per_sample * video_clock_;
    if (produced_ < std::min(last, last_played)) {
        const std::uint64_t elapsed = (produced_ * steps_per_sample - start_ * steps_per_cycle) * video_clock_;
        std::uint64_t index = elapsed / whole;
        std::uint64_t rest = elapsed % whole;
        for (; produced_ < std::min(last, last_played); ++produced_) {
            const auto at = static_cast<std::int64_t>((rest << fraction_bits) / whole);
            const auto near = static_cast<std::size_t>(std::min<std::uint64_t>(index, frames_.size() - 1U));
            for (std::size_t side = 0; side < 2; ++side) {
                samples_.push_back(interpolate(neighbour(near, 3)[side], neighbour(near, 2)[side], neighbour(near, 1)[side], neighbour(near, 0)[side], at));
            }
            index += step / whole;
            rest += step % whole;
            if (rest >= whole) {
                rest -= whole;
                ++index;
            }
        }
    }
    silence(last);
}

// L'échantillon `back` places avant `index` ; avant le début, ceux du tampon
// précédent.
const AudioOutput::Frame& AudioOutput::neighbour(std::size_t index, std::size_t back) const noexcept {
    return index >= back ? frames_[index - back] : history_[history_.size() + index - back];
}

std::vector<std::int16_t> AudioOutput::take() { return std::exchange(samples_, {}); }

} // namespace ravenemu::n64
