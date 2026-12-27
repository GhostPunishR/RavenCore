#pragma once

#include "voice/speech_analyzer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Les sons de la parole, et le spectre que chacun doit avoir. Aucun
// enregistrement n'a servi à les régler : une voyelle est décrite par ses
// formants, les résonances de la bouche, et une consonne par le souffle ou le
// silence qui la fait.
namespace ravenemu::n64 {

enum class Phone : std::uint8_t {
    silence,       // bouche fermée, sans voix : avant p, t, k
    voiced_silence, // de même avant b, d, g
    iy, ih, eh, ae, ax, ah, aa, ao, uh, uw, // voyelles anglaises, de « see » à « too »
    ey, ay, oy, aw, ow,                      // diphtongues
    er, ar, or_, air, ear,                   // voyelles colorées par un r
    y, w, r, l, dark_l,
    m, n, ng,
    h, s, z, sh, zh, f, v, th, dh,
    p, t, k, b, d, g, ch, jh,
    a, i, u, e, o, flap, f_u,                // propres au japonais
    count,
};

// Un instant d'un son.
struct SpeechTarget {
    enum class Kind : std::uint8_t { silence, voice, breath };

    Kind kind = Kind::silence;
    // Voix : les trois premiers formants. Souffle : le centre et les limites de
    // la bande où il est fort. En Hz, pour une voix d'homme.
    std::array<float, 3> frequencies{};
    float level = 0;   // en dB sous le plus fort de la phrase
    float voicing = 0; // de 0 à 1
    std::uint8_t shortest = 1; // en trames
    std::uint8_t longest = 1;
    float depth = 0; // du souffle hors de sa bande, en dB sous son centre
};

// Les instants d'un son, dans l'ordre.
[[nodiscard]] std::span<const SpeechTarget> targets_of(Phone phone) noexcept;

// Le spectre attendu, en dB autour de sa moyenne, pour une bouche `scale` fois
// plus courte que celle d'un homme : ses résonances montent d'autant.
using SpeechShape = std::array<float, SpeechFrame::band_count>;
[[nodiscard]] SpeechShape shape_of(const SpeechTarget& target, float scale) noexcept;

} // namespace ravenemu::n64
