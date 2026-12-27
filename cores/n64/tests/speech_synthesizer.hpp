#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <random>
#include <utility>
#include <vector>

// Une voix de synthèse rudimentaire : des impulsions ou du souffle, passés dans
// des résonances. Elle ne partage rien avec le reconnaisseur, qui décrit les sons
// par leur spectre.
namespace ravenemu::n64::testing {

class SpeechSynthesizer {
public:
    static constexpr double rate = 16'000;

    // `pitch` : la hauteur de la voix, en Hz ; `mouth` : 1 pour un homme, 1,2 pour
    // un enfant ; `volume` : l'amplitude des voyelles.
    explicit SpeechSynthesizer(double pitch = 120, double mouth = 1, double volume = 6000) : pitch_(pitch), mouth_(mouth), volume_(volume) {}

    SpeechSynthesizer& vowel(double f1, double f2, double f3, int milliseconds, double strength = 1) {
        const auto count = samples(milliseconds);
        std::vector<double> sound(count);
        for (auto& value : sound) {
            phase_ += pitch_ / rate;
            if (phase_ >= 1) {
                phase_ -= 1;
                value = 1;
            }
        }
        // La gorge adoucit les impulsions.
        double low = 0;
        for (auto& value : sound) value = low += (value - low) * 0.12;
        for (const double formant : {f1, f2, f3, 3500.0, 4500.0}) resonate(sound, formant * mouth_, 60 + formant * 0.04);
        add(sound, strength);
        return *this;
    }
    SpeechSynthesizer& breath(double centre, double width, int milliseconds, double strength) {
        std::vector<double> sound(samples(milliseconds));
        std::uniform_real_distribution<double> noise(-1, 1);
        for (auto& value : sound) value = noise(random_);
        resonate(sound, centre, width);
        resonate(sound, centre, width);
        add(sound, strength);
        return *this;
    }
    SpeechSynthesizer& pause(int milliseconds) {
        sound_.insert(sound_.end(), samples(milliseconds), 0);
        return *this;
    }

    // Avec le souffle d'un micro, `noise` au plus.
    [[nodiscard]] std::vector<std::int16_t> samples_with_noise(int noise = 8) {
        std::uniform_int_distribution<int> hiss(-noise, noise);
        std::vector<std::int16_t> result;
        result.reserve(sound_.size());
        for (const double value : sound_) result.push_back(static_cast<std::int16_t>(std::clamp(value + hiss(random_), -32768.0, 32767.0)));
        return result;
    }

private:
    static std::size_t samples(int milliseconds) { return static_cast<std::size_t>(milliseconds) * 16; }

    static void resonate(std::vector<double>& sound, double frequency, double bandwidth) {
        const double radius = std::exp(-std::numbers::pi * bandwidth / rate);
        const double a1 = 2 * radius * std::cos(2 * std::numbers::pi * frequency / rate), a2 = -radius * radius;
        double y1 = 0, y2 = 0;
        for (auto& value : sound) {
            const double y = value * (1 - a1 - a2) + a1 * y1 + a2 * y2;
            y2 = std::exchange(y1, y);
            value = y;
        }
    }
    void add(std::vector<double>& sound, double strength) {
        double energy = 0;
        for (const double value : sound) energy += value * value;
        const double gain = energy > 0 ? volume_ * strength / std::sqrt(energy / static_cast<double>(sound.size())) : 0;
        for (std::size_t i = 0; i < sound.size(); ++i) {
            // Sans claquement au bord : 8 ms de montée et de descente.
            const double edge = std::min({1.0, static_cast<double>(i) / 128, static_cast<double>(sound.size() - i) / 128});
            sound_.push_back(sound[i] * gain * edge);
        }
    }

    double pitch_, mouth_, volume_;
    double phase_ = 0;
    std::vector<double> sound_;
    std::minstd_rand random_{1};
};

} // namespace ravenemu::n64::testing
