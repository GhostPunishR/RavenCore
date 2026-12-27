#include "voice/heard_speech.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ravenemu::n64 {
namespace {

constexpr float shape_range = 26;
// Le même léger bruit de fond pour toutes les voix : sous ce niveau, le silence
// d'une pièce et celui d'un studio se ressemblent.
constexpr float background_depth = 45;
// Part de l'écart moyen entre la voix et les sons attendus mise sur le compte du
// micro ; le reste vient de ce qui a été dit.
constexpr float microphone_share = 0.47F;
constexpr float full_confidence_frames = 40;

float decibels(float power) noexcept { return 10.0F * std::log10(power); }
float power_of(float half_decibels) noexcept { return std::pow(10.0F, half_decibels / 20.0F); }

// Le spectre d'un bruit égal partout, accentué comme l'est la voix ; sa somme
// sur toutes les fréquences vaut 1.
const SpeechShape& background_shape() noexcept {
    static const auto table = [] {
        SpeechShape shape{};
        float sum = 0;
        for (std::size_t band = 0; band < shape.size(); ++band) {
            const double low = speech::band_edges[band], high = speech::band_edges[band + 1];
            const double angle = 3.14159265358979 * (low + high) / speech::sample_rate;
            shape[band] = static_cast<float>(1.0 + speech::pre_emphasis * speech::pre_emphasis - 2.0 * speech::pre_emphasis * std::cos(angle));
            sum += shape[band] * static_cast<float>((high - low) / speech::bin_width);
        }
        for (auto& value : shape) value /= sum;
        return shape;
    }();
    return table;
}

// Le niveau que dépasse une part donnée des trames.
float level_above(std::span<const SpeechFrame> speech, std::size_t numerator, std::size_t denominator) {
    std::vector<std::uint8_t> levels;
    levels.reserve(speech.size());
    for (const auto& frame : speech) levels.push_back(frame.level);
    const auto chosen = levels.begin() + static_cast<std::ptrdiff_t>(levels.size() * numerator / denominator);
    std::ranges::nth_element(levels, chosen);
    return static_cast<float>(*chosen) / 2.0F;
}

// Le spectre moyen d'une voyelle, pour cette bouche.
SpeechShape average_vowel(float scale) noexcept {
    constexpr std::array vowels{Phone::iy, Phone::ih, Phone::eh, Phone::ae, Phone::ah, Phone::aa, Phone::ao, Phone::uw, Phone::er};
    SpeechShape average{};
    for (const auto vowel : vowels) {
        auto shape = shape_of(targets_of(vowel).front(), scale);
        flatten(shape);
        for (std::size_t band = 0; band < shape.size(); ++band) average[band] += shape[band] / static_cast<float>(vowels.size());
    }
    return average;
}

// Une phrase mêle tous les sons : ce que ses voyelles ont en commun de trop, ou
// de moins, que la moyenne attendue vient du micro et de la personne.
void remove_microphone(std::vector<HeardFrame>& frames, float scale) noexcept {
    SpeechShape sum{};
    float count = 0;
    for (const auto& frame : frames) {
        if (frame.level <= -15.0F || frame.voicing <= 0.5F) continue;
        for (std::size_t band = 0; band < sum.size(); ++band) sum[band] += frame.shape[band];
        ++count;
    }
    if (count < 4) return;
    const auto expected = average_vowel(scale);
    const float weight = microphone_share * std::min(1.0F, count / full_confidence_frames + 0.4F);
    for (auto& frame : frames) {
        for (std::size_t band = 0; band < sum.size(); ++band) frame.shape[band] -= weight * (sum[band] / count - expected[band]);
    }
}

} // namespace

void flatten(SpeechShape& shape) noexcept {
    const float floor = *std::ranges::max_element(shape) - shape_range;
    float mean = 0;
    for (auto& value : shape) {
        value = std::max(value, floor);
        mean += value / static_cast<float>(shape.size());
    }
    for (auto& value : shape) value -= mean;
}

HeardSpeech hear_speech(std::span<const SpeechFrame> speech, float scale) {
    HeardSpeech heard;
    if (speech.empty()) return heard;
    const float loudest = level_above(speech, 9, 10);
    const float background = std::pow(10.0F, (loudest - background_depth) / 10.0F);
    heard.background = decibels(power_of(2.0F * level_above(speech, 1, 20)) + background) - loudest;
    heard.frames.reserve(speech.size());
    for (const auto& frame : speech) {
        auto& result = heard.frames.emplace_back();
        const float power = power_of(frame.level);
        result.level = decibels(power + background) - loudest;
        for (std::size_t band = 0; band < result.shape.size(); ++band)
            result.shape[band] = decibels(power_of(frame.bands[band]) + background * background_shape()[band]);
        flatten(result.shape);
        // Même dans une voix pure, la mesure n'atteint pas 100, et un souffle n'y
        // est pas à zéro.
        result.voicing = std::clamp((static_cast<float>(frame.voicing) * power / (power + background) - 39.0F) / 36.0F, 0.0F, 1.0F);
    }
    remove_microphone(heard.frames, scale);
    return heard;
}

} // namespace ravenemu::n64
