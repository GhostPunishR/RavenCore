#include "check.hpp"
#include "speech_synthesizer.hpp"
#include "voice/heard_speech.hpp"
#include "voice/pronunciation.hpp"
#include "voice/speech_analyzer.hpp"
#include "voice/speech_recorder.hpp"
#include "voice/word_matcher.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

// La reconnaissance de la parole : analyse, découpage, sons des mots et
// comparaison, sur des voix fabriquées ici.
namespace {

using namespace ravenemu::n64;
using ravenemu::n64::testing::SpeechSynthesizer;
using ravenemu::testing::check;

using Samples = std::vector<std::int16_t>;
using Codes = std::vector<std::uint16_t>;

std::vector<SpeechFrame> frames_of(const Samples& samples) {
    std::vector<SpeechFrame> frames;
    for (std::size_t at = 0; at + speech::window <= samples.size(); at += speech::hop)
        frames.push_back(speech::analyze(std::span{samples}.subspan(at).first<speech::window>()));
    return frames;
}

void analysis_measures_pitch_and_bands() {
    const auto voiced = frames_of(SpeechSynthesizer{}.vowel(500, 1500, 2500, 200).samples_with_noise());
    const auto breath = frames_of(SpeechSynthesizer{}.breath(5000, 1500, 200, 0.3).samples_with_noise());
    const auto silence = speech::analyze(std::array<std::int16_t, speech::window>{});
    const auto& voice_frame = voiced[voiced.size() / 2];
    const auto& breath_frame = breath[breath.size() / 2];
    check(voice_frame.voicing > 85 && breath_frame.voicing < 60, "une voyelle est voisée, un souffle non");
    check(silence.level == 0 && silence.voicing == 0 && std::ranges::max(silence.bands) == 0, "le silence n'a rien");
    // 500 Hz est dans la bande 3, 5000 Hz dans la 16.
    check(voice_frame.bands[3] > voice_frame.bands[1] && voice_frame.bands[3] > voice_frame.bands[6] + 10, "le premier formant ressort");
    check(std::ranges::max_element(breath_frame.bands) - breath_frame.bands.begin() == 16, "le souffle est au plus fort dans sa bande");
    // Dix fois moins fort : 20 dB, soit 40 demi-décibels.
    const auto quiet = frames_of(SpeechSynthesizer{120, 1, 600}.vowel(500, 1500, 2500, 200).samples_with_noise(0));
    const int drop = voice_frame.level - quiet[quiet.size() / 2].level;
    check(drop >= 39 && drop <= 41, "le niveau se compte en demi-décibels");
}

void codes_become_phones() {
    check(from_sound_codes(Codes{0x3F9, 0x009}) == Pronunciation{Phone::s, Phone::iy}, "le premier numéro d'un son");
    check(from_sound_codes(Codes{0x3FC, 0x039}) == Pronunciation{Phone::s, Phone::iy}, "ses variantes");
    check(from_sound_codes(Codes{0x003, 0x006, 0x405}) == Pronunciation{Phone::silence, Phone::voiced_silence, Phone::h}, "silences et dernier son");
    check(from_sound_codes(Codes{0x426, 0x009, 0x43B}) == Pronunciation{Phone::iy}, "une attaque ne s'entend pas");
    for (const auto wrong : {0x000, 0x004, 0x43E, 0xFFFF})
        check(from_sound_codes(Codes{0x009, static_cast<std::uint16_t>(wrong)}).empty(), "un numéro inconnu refuse le mot");
}

void kana_become_phones() {
    using enum Phone;
    check(from_kana(Codes{0x82A9, 0x82A2}) == Pronunciation{k, a, i}, "か い");
    check(from_kana(Codes{0x834A, 0x8343}) == Pronunciation{k, a, i}, "les mêmes en katakanas");
    check(from_kana(Codes{0x82AB, 0x82E1}) == Pronunciation{k, y, a}, "き et un petit ゃ");
    check(from_kana(Codes{0x82B5, 0x82E3}) == Pronunciation{sh, u}, "し et un petit ゅ");
    check(from_kana(Codes{0x8374, 0x8340}) == Pronunciation{f_u, a}, "フ et un petit ァ");
    check(from_kana(Codes{0x8345, 0x8342}) == Pronunciation{w, i}, "ウ et un petit ィ");
    check(from_kana(Codes{0x82E0, 0x82C1, 0x82C6}) == Pronunciation{m, o, silence, silence, t, o}, "une consonne doublée");
    check(from_kana(Codes{0x82A0, 0x82C2}) == Pronunciation{a, silence, t, s, u}, "あ つ");
    check(from_kana(Codes{0x82A0, 0x82B6, 0x82F1}) == Pronunciation{a, voiced_silence, jh, i, n}, "あ じ ん");
    check(from_kana(Codes{0x8380, 0x815B}) == Pronunciation{m, u, u}, "une voyelle allongée, après le trou du Shift-JIS");
    check(from_kana(Codes{0x8396}) == Pronunciation{k, e}, "le dernier katakana");
    for (const auto wrong : {0x829E, 0x82F2, 0x833F, 0x837F, 0x8397, 0x0041, 0x815B})
        check(from_kana(Codes{static_cast<std::uint16_t>(wrong)}).empty(), "un autre caractère refuse le mot");
    check(from_kana(Codes{0x82F1, 0x815B}).empty(), "rien à allonger après ん");
}

void words_can_be_read() {
    using enum Phone;
    check(spelling({s, silence, k, ay}) == "skeye" && spelling({sh, uw}) == "shoo" && spelling({f_u, u, flap, o}) == "furo", "écriture phonétique");
    for (std::size_t i = 2; i < static_cast<std::size_t>(count); ++i) check(!spelling({static_cast<Phone>(i)}).empty(), "chaque son a des lettres");
}

// Six mots, prononcés par la voix de synthèse et écrits avec les numéros du jeu.
struct SpokenWord {
    const char* name;
    Codes codes;
    std::function<void(SpeechSynthesizer&)> say;
};
const std::vector<SpokenWord>& spoken_words() {
    static const std::vector<SpokenWord> words{
        {"see", {0x3F9, 0x009}, [](auto& voice) { voice.breath(5600, 1800, 140, 0.25).vowel(290, 2300, 3000, 260, 0.6); }},
        {"shoe", {0x3FF, 0x0D2}, [](auto& voice) { voice.breath(3200, 1200, 150, 0.35).vowel(330, 1150, 2250, 250, 0.5); }},
        {"oh", {0x1F8}, [](auto& voice) { voice.vowel(540, 1000, 2400, 160).vowel(390, 850, 2350, 160, 0.7); }},
        {"eye", {0x195}, [](auto& voice) { voice.vowel(740, 1200, 2500, 180).vowel(550, 1600, 2500, 50).vowel(390, 2000, 2600, 130, 0.7); }},
        {"sauce", {0x3F9, 0x123, 0x3F9}, [](auto& voice) { voice.breath(5600, 1800, 120, 0.25).vowel(590, 890, 2450, 220).breath(5600, 1800, 150, 0.2); }},
        {"key", {0x3C9, 0x009}, [](auto& voice) { voice.breath(2300, 1000, 50, 0.15).vowel(290, 2300, 3000, 280, 0.6); }},
    };
    return words;
}

std::vector<Pronunciation> dictionary() {
    std::vector<Pronunciation> words;
    for (const auto& word : spoken_words()) words.push_back(from_sound_codes(word.codes));
    return words;
}

void words_are_recognized() {
    const auto words = dictionary();
    // Un homme, une femme, un enfant qui parle bas, un tout-petit.
    for (const auto& [pitch, mouth, volume] : {std::array{110.0, 1.0, 6000.0}, std::array{200.0, 1.13, 5000.0}, std::array{260.0, 1.25, 1200.0}, std::array{300.0, 1.4, 3000.0}}) {
        for (std::size_t expected = 0; expected < words.size(); ++expected) {
            SpeechSynthesizer voice{pitch, mouth, volume};
            spoken_words()[expected].say(voice);
            const auto matches = match_words(frames_of(voice.samples_with_noise()), words);
            const auto name = std::string{spoken_words()[expected].name} + " à " + std::to_string(static_cast<int>(pitch)) + " Hz";
            check(matches.size() == words.size() && matches.front().word == expected, name + " est reconnu");
            check(matches.front().distance < 0.62F && std::ranges::is_sorted(matches, {}, &WordMatch::distance), "du plus proche au plus lointain");
        }
    }
}

void unknown_words_are_left_out() {
    SpeechSynthesizer voice;
    spoken_words()[0].say(voice);
    const auto frames = frames_of(voice.samples_with_noise());
    const std::vector<Pronunciation> words{{}, from_sound_codes(Codes{0x1F8}), {}, from_sound_codes(Codes{0x3F9, 0x009})};
    const auto matches = match_words(frames, words);
    check(matches.size() == 2 && matches[0].word == 3 && matches[1].word == 1, "un mot vide n'est jamais reconnu");
    check(match_words({}, words).empty() && match_words(frames, std::span<const Pronunciation>{}).empty(), "sans parole ou sans mots, rien");
    // Plus de sons que de trames : il ne tient pas.
    check(match_words(std::span{frames}.first(1), std::vector<Pronunciation>{Pronunciation(20, Phone::s)}).empty(), "un mot trop long pour ce qui est dit");
    const auto noise = frames_of(SpeechSynthesizer{}.breath(700, 3000, 400, 1).samples_with_noise());
    check(match_words(noise, words).front().distance > 0.85F, "un bruit n'est pas un mot");
}

// Un micro qui favorise les aigus de 6 dB : une part en est retirée.
void the_microphone_matters_less() {
    SpeechSynthesizer voice;
    spoken_words()[3].say(voice);
    const auto plain = frames_of(voice.samples_with_noise());
    auto coloured = plain;
    for (auto& frame : coloured)
        for (std::size_t band = frame.bands.size() / 2; band < frame.bands.size(); ++band) frame.bands[band] = static_cast<std::uint8_t>(frame.bands[band] + 12);
    const auto expected = hear_speech(plain, 1), heard = hear_speech(coloured, 1);
    float difference = 0, count = 0;
    for (std::size_t i = 0; i < plain.size(); ++i) {
        if (expected.frames[i].voicing <= 0.5F || expected.frames[i].level <= -15) continue;
        for (std::size_t band = 0; band < expected.frames[i].shape.size(); ++band) difference += std::abs(heard.frames[i].shape[band] - expected.frames[i].shape[band]);
        count += static_cast<float>(expected.frames[i].shape.size());
    }
    check(count > 0 && difference / count < 2.4F, "moins des trois décibels d'écart de chaque côté");
}

struct Recording {
    std::vector<SpeechFrame> speech;
    std::size_t begins = 0, ends = 0; // trames
    unsigned before = 0, after = 0;   // bruit de fond mesuré au début et à la fin
};
Recording record(const Samples& samples, SpeechRecorder& recorder, const std::function<bool(std::size_t)>& open = [](std::size_t) { return true; }) {
    Recording result;
    std::size_t frame = 0;
    for (const auto& heard : frames_of(samples)) {
        recorder.hear(heard, open(frame));
        ++frame;
        if (recorder.speaking() && result.begins == 0) {
            result.begins = frame;
            result.before = recorder.background();
        }
        if (recorder.finished() && result.ends == 0) {
            result.ends = frame;
            result.after = recorder.background();
        }
    }
    if (recorder.finished()) result.speech = recorder.speech();
    return result;
}

void recorder_cuts_out_the_speech() {
    // 480 ms de silence, 400 ms de voix coupée d'un court silence, puis du silence.
    const auto said = SpeechSynthesizer{}.pause(480).vowel(500, 1500, 2500, 160).pause(80).vowel(500, 1500, 2500, 160).pause(800).samples_with_noise();
    SpeechRecorder recorder;
    check(record(said, recorder).begins == 0, "arrêté, il n'écoute pas");
    recorder.start();
    const auto once = record(said, recorder);
    check(once.begins >= 30 && once.begins <= 34, "la voix commence quand on parle");
    check(once.ends >= 82 && once.ends <= 87, "et finit une demi-seconde après");
    check(once.speech.size() >= 25 && once.speech.size() <= 29, "il ne reste que la voix, court silence compris");
    check(!recorder.speaking() && recorder.background() < 80, "le bruit de la pièce est mesuré");
    recorder.stop();
    check(!recorder.finished() && recorder.speech().empty(), "arrêté, il oublie tout");
}

void recorder_ignores_noise() {
    const auto noisy = SpeechSynthesizer{}.pause(1500).samples_with_noise(600);
    const auto click = SpeechSynthesizer{}.pause(320).breath(3000, 3000, 12, 1).pause(500).samples_with_noise();
    SpeechRecorder recorder;
    recorder.start();
    check(record(noisy, recorder).begins == 0, "un bruit constant n'est pas une voix");
    SpeechRecorder other;
    other.start();
    check(record(click, other).begins == 0, "un claquement non plus");
    const auto over_noise = SpeechSynthesizer{}.pause(500).vowel(500, 1500, 2500, 300).pause(700).samples_with_noise(150);
    SpeechRecorder third;
    third.start();
    const auto heard = record(over_noise, third);
    check(heard.ends != 0 && heard.speech.size() >= 17 && heard.speech.size() <= 22, "une voix au-dessus d'un bruit est bien découpée");
}

void recorder_obeys_the_microphone_switch() {
    const auto said = SpeechSynthesizer{}.pause(320).vowel(500, 1500, 2500, 2000).samples_with_noise();
    SpeechRecorder recorder;
    recorder.start();
    check(record(said, recorder, [](std::size_t) { return false; }).begins == 0, "micro coupé, rien");
    recorder.start();
    const auto pushed = record(said, recorder, [](std::size_t frame) { return frame < 50; });
    check(pushed.ends >= 78 && pushed.ends <= 82, "le couper finit le mot");
    check(pushed.speech.size() >= 28 && pushed.speech.size() <= 34, "ce qui suit n'est pas entendu");
    const auto endless = SpeechSynthesizer{}.pause(320).vowel(500, 1500, 2500, 6000).samples_with_noise();
    recorder.start();
    const auto cut = record(endless, recorder);
    check(cut.ends != 0 && cut.speech.size() <= SpeechRecorder::longest, "une voix sans fin s'arrête au bout de quatre secondes");
    check(cut.after == cut.before, "et n'est pas prise pour du bruit");
}

} // namespace

int main() {
    try {
        analysis_measures_pitch_and_bands();
        codes_become_phones();
        kana_become_phones();
        words_can_be_read();
        words_are_recognized();
        unknown_words_are_left_out();
        the_microphone_matters_less();
        recorder_cuts_out_the_speech();
        recorder_ignores_noise();
        recorder_obeys_the_microphone_switch();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
