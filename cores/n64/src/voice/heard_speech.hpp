#pragma once

#include "voice/phone.hpp"
#include "voice/speech_analyzer.hpp"

#include <span>
#include <vector>

// Ce qui a été dit, ramené à ce que décrivent les sons attendus : ni la
// puissance de la voix, ni le bruit de la pièce, ni le timbre du micro ne
// doivent compter.
namespace ravenemu::n64 {

struct HeardFrame {
    SpeechShape shape{}; // en dB, autour de sa moyenne
    float level = 0;     // en dB sous le plus fort de la phrase
    float voicing = 0;   // de 0 à 1
};

struct HeardSpeech {
    std::vector<HeardFrame> frames;
    float background = 0; // le plus faible de la phrase, comme `level`
};

// `scale` : la bouche supposée (shape_of).
[[nodiscard]] HeardSpeech hear_speech(std::span<const SpeechFrame> speech, float scale);

// Écrête un spectre `shape_range` dB sous son maximum et le recentre : plus bas,
// il ne dit plus rien du son.
void flatten(SpeechShape& shape) noexcept;

} // namespace ravenemu::n64
