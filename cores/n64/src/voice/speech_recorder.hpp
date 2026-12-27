#pragma once

#include "voice/speech_analyzer.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// Attend qu'on parle, et retient ce qui est dit jusqu'au silence.
namespace ravenemu::n64 {

class SpeechRecorder {
public:
    static constexpr std::size_t longest = 256; // trames, soit 4 s

    // Repart de zéro : la prochaine voix sera retenue.
    void start() noexcept {
        frames_.clear();
        phase_ = Phase::waiting;
        run_ = 0;
    }
    void stop() noexcept {
        frames_.clear();
        phase_ = Phase::stopped;
    }

    // Une trame du micro. `open` faux : le jeu a coupé le micro, il n'entend
    // rien ; le bruit de la pièce, lui, continue d'être mesuré.
    void hear(const SpeechFrame& frame, bool open);

    [[nodiscard]] bool speaking() const noexcept { return phase_ == Phase::speaking; }
    [[nodiscard]] bool finished() const noexcept { return phase_ == Phase::finished; }

    // Une fois fini : la parole seule, sans le silence autour.
    [[nodiscard]] std::vector<SpeechFrame> speech() const;
    // Le niveau du bruit de la pièce, en demi-décibels.
    [[nodiscard]] unsigned background() const noexcept { return background_ / background_unit; }

    template <class Archive>
    void serialize(Archive& archive) {
        archive.dynamic(frames_, longest);
        archive(phase_, run_, background_);
        archive.require(phase_ <= Phase::finished && background_ <= 0xFFU * background_unit);
    }

private:
    enum class Phase : std::uint8_t { stopped, waiting, speaking, finished };
    static constexpr std::uint32_t background_unit = 16;

    void follow_background(unsigned level) noexcept;

    std::vector<SpeechFrame> frames_;
    Phase phase_ = Phase::stopped;
    std::uint32_t run_ = 0; // trames de suite avec une voix, puis sans
    std::uint32_t background_ = 0xFFU * background_unit;
};

} // namespace ravenemu::n64
