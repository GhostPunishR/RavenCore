#pragma once

#include "voice/pronunciation.hpp"
#include "voice/speech_analyzer.hpp"

#include <cstddef>
#include <span>
#include <vector>

// Compare ce qui a été dit aux mots que le jeu attend.
namespace ravenemu::n64 {

struct WordMatch {
    std::size_t word = 0;
    float distance = 0; // de 0,4 à 0,7 pour un mot bien dit ; plus de 0,85 : ce n'en est pas un
};

// Les mots du plus proche au plus éloigné. `words` vides : jamais reconnus.
[[nodiscard]] std::vector<WordMatch> match_words(std::span<const SpeechFrame> speech, std::span<const Pronunciation> words);

} // namespace ravenemu::n64
