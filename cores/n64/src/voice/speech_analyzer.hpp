#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// L'analyse de la voix : le son du micro, découpé en trames de 16 ms, devient
// une suite de spectres grossiers, dans lesquels une syllabe se reconnaît.
namespace ravenemu::n64 {

struct SpeechFrame {
    static constexpr std::size_t band_count = 18;

    // Énergie de chaque bande, du grave à l'aigu, en demi-décibels.
    std::array<std::uint8_t, band_count> bands{};
    std::uint8_t level = 0;   // de toute la trame, en demi-décibels
    std::uint8_t voicing = 0; // de 0 (souffle) à 100 (cordes vocales)

    template <class Archive>
    void serialize(Archive& archive) { archive(bands, level, voicing); }
};

namespace speech {

constexpr unsigned sample_rate = 16'000;
constexpr std::size_t hop = 256;    // d'une trame à la suivante
constexpr std::size_t window = 512; // ce que chacune regarde
constexpr double bin_width = static_cast<double>(sample_rate) / window;

// Les limites des bandes, en Hz : régulières jusqu'à 1000 Hz, puis de plus en
// plus larges, comme l'oreille.
constexpr std::array<double, SpeechFrame::band_count + 1> band_edges{
    100, 220, 340, 460, 590, 730, 880, 1050, 1250, 1480, 1750, 2060, 2420, 2840, 3340, 3920, 4600, 5700, 7600};

// Accentue les aigus, comme le fait l'air entre la bouche et l'oreille.
constexpr double pre_emphasis = 0.97;

// `samples` : les `window` derniers échantillons.
[[nodiscard]] SpeechFrame analyze(std::span<const std::int16_t, window> samples) noexcept;

} // namespace speech
} // namespace ravenemu::n64
