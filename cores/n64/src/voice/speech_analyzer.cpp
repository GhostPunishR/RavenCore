#include "voice/speech_analyzer.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace ravenemu::n64::speech {
namespace {

using Spectrum = std::array<std::complex<float>, window>;

// Transformée de Fourier rapide, en place.
void transform(Spectrum& values) noexcept {
    static const auto rotations = [] {
        std::array<std::complex<float>, window / 2> table;
        for (std::size_t i = 0; i < table.size(); ++i) {
            const double angle = -2.0 * std::numbers::pi * static_cast<double>(i) / window;
            table[i] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
        }
        return table;
    }();
    for (std::size_t i = 1, j = 0; i < window; ++i) {
        std::size_t bit = window / 2;
        for (; (j & bit) != 0; bit /= 2) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(values[i], values[j]);
    }
    for (std::size_t size = 2; size <= window; size *= 2) {
        for (std::size_t start = 0; start < window; start += size) {
            for (std::size_t k = 0; k < size / 2; ++k) {
                const auto other = values[start + k + size / 2] * rotations[k * (window / size)];
                values[start + k + size / 2] = values[start + k] - other;
                values[start + k] += other;
            }
        }
    }
}

std::uint8_t half_decibels(double energy) noexcept { return static_cast<std::uint8_t>(std::clamp(20.0 * std::log10(energy + 1.0), 0.0, 255.0)); }

// La plus forte répétition du signal entre 70 et 400 Hz, rapportée à son
// énergie : son autocorrélation est la transformée de son spectre de puissance.
std::uint8_t find_voicing(Spectrum power) noexcept {
    transform(power);
    const float energy = power[0].real();
    if (energy <= 0.0F) return 0;
    float best = 0.0F;
    for (std::size_t lag = sample_rate / 400; lag <= sample_rate / 70; ++lag) {
        // La fenêtre recouvre d'autant moins sa copie qu'elle est décalée.
        const float overlap = 1.0F - static_cast<float>(lag) / window;
        best = std::max(best, power[lag].real() / (energy * overlap * overlap));
    }
    return static_cast<std::uint8_t>(std::clamp(best * 100.0F, 0.0F, 100.0F));
}

} // namespace

SpeechFrame analyze(std::span<const std::int16_t, window> samples) noexcept {
    static const auto shape = [] {
        std::array<float, window> table;
        for (std::size_t i = 0; i < window; ++i) table[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * (static_cast<double>(i) + 0.5) / window));
        return table;
    }();
    Spectrum spectrum, plain;
    float previous = samples[0];
    for (std::size_t i = 0; i < window; ++i) {
        const float value = samples[i];
        spectrum[i] = shape[i] * (value - static_cast<float>(pre_emphasis) * previous);
        plain[i] = shape[i] * value;
        previous = value;
    }
    transform(spectrum);
    transform(plain);
    SpeechFrame frame;
    std::size_t bin = static_cast<std::size_t>(band_edges[0] / bin_width) + 1;
    double total = 0;
    for (std::size_t band = 0; band < SpeechFrame::band_count; ++band) {
        double energy = 0;
        const auto first = bin;
        for (; static_cast<double>(bin) * bin_width < band_edges[band + 1]; ++bin) energy += std::norm(spectrum[bin]);
        total += energy;
        frame.bands[band] = half_decibels(energy / static_cast<double>(bin - first) / window);
    }
    frame.level = half_decibels(total / window);
    // La hauteur de la voix s'entend dans le grave.
    for (std::size_t i = 0; i < window; ++i) {
        const auto mirrored = static_cast<double>(std::min(i, window - i)) * bin_width;
        plain[i] = mirrored > 60.0 && mirrored < 1500.0 ? std::norm(plain[i]) : 0.0F;
    }
    frame.voicing = find_voicing(plain);
    return frame;
}

} // namespace ravenemu::n64::speech
