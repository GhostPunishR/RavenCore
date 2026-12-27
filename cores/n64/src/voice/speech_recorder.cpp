#include "voice/speech_recorder.hpp"

#include <algorithm>

namespace ravenemu::n64 {
namespace {

// Niveaux en demi-décibels, durées en trames de 16 ms.
constexpr unsigned above_background = 24; // une voix dépasse le bruit d'au moins 12 dB
constexpr unsigned faintest_voice = 80;   // le souffle d'un micro sans voix reste dessous
constexpr unsigned below_peak = 70;       // 35 dB sous sa voix, on ne parle plus
constexpr std::uint32_t voice_begins = 3;
constexpr std::uint32_t voice_ends = 30;
constexpr std::size_t kept_before = 12; // les premiers sons d'un mot sont souvent faibles

// Au bord d'un mot, on ne garde que ce qui compte pour le reconnaître.
constexpr unsigned edge_below_peak = 44;
constexpr unsigned edge_above_background = 12;

unsigned peak_of(const std::vector<SpeechFrame>& frames) noexcept {
    unsigned peak = 0;
    for (const auto& frame : frames) peak = std::max<unsigned>(peak, frame.level);
    return peak;
}

} // namespace

// Descend vite vers un moment calme, remonte lentement : une voix n'est pas du
// bruit, mais un ventilateur qui démarre finit par en être.
void SpeechRecorder::follow_background(unsigned level) noexcept {
    const std::uint32_t heard = level * background_unit;
    if (heard < background_) background_ -= (background_ - heard + 3) / 4;
    else background_ += std::min<std::uint32_t>(heard - background_, 2);
}

void SpeechRecorder::hear(const SpeechFrame& frame, bool open) {
    if (phase_ != Phase::speaking) follow_background(frame.level);
    const unsigned level = open ? frame.level : 0;
    if (phase_ == Phase::waiting) {
        if (frames_.size() >= kept_before + voice_begins) frames_.erase(frames_.begin());
        frames_.push_back(open ? frame : SpeechFrame{});
        run_ = level >= std::max(background() + above_background, faintest_voice) ? run_ + 1 : 0;
        if (run_ < voice_begins) return;
        phase_ = Phase::speaking;
        run_ = 0;
    } else if (phase_ == Phase::speaking) {
        frames_.push_back(open ? frame : SpeechFrame{});
        const unsigned peak = peak_of(frames_);
        const bool quiet = level < background() + edge_above_background || level + below_peak < peak;
        run_ = quiet ? run_ + 1 : 0;
        if (run_ >= voice_ends || frames_.size() >= longest) phase_ = Phase::finished;
    }
}

std::vector<SpeechFrame> SpeechRecorder::speech() const {
    const unsigned peak = peak_of(frames_);
    const unsigned edge = std::max(peak - std::min(peak, edge_below_peak), background() + edge_above_background);
    const auto loud = [edge](const SpeechFrame& frame) { return frame.level >= edge; };
    auto first = std::ranges::find_if(frames_, loud);
    if (first == frames_.end()) return {};
    auto last = std::find_if(frames_.rbegin(), frames_.rend(), loud).base();
    if (first != frames_.begin()) --first;
    if (last != frames_.end()) ++last;
    return {first, last};
}

} // namespace ravenemu::n64
