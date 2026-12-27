#pragma once

#include "serial/joybus.hpp"
#include "voice/pronunciation.hpp"
#include "voice/speech_analyzer.hpp"
#include "voice/speech_recorder.hpp"
#include "voice/word_matcher.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Le micro de « Hey You, Pikachu! » (VRU, NUS-020), qui prend la place d'une
// manette. Il reconnaît les mots tout seul : le jeu lui envoie son dictionnaire,
// lui dit d'écouter, et reçoit le numéro des mots les plus proches de ce qu'il a
// entendu. Le temps passe pour lui avec le son qu'on lui donne.
namespace ravenemu::n64 {

// L'appareil américain et le japonais ne se remplacent pas : ils ne lisent pas les
// mots de la même façon.
enum class VoiceRegion : std::uint8_t { american, japanese };

class VoiceUnit {
public:
    static constexpr unsigned sample_rate = speech::sample_rate;
    static constexpr std::size_t most_words = 255;

    explicit VoiceUnit(VoiceRegion region = VoiceRegion::american) noexcept : region_(region) {}

    // Le jeu réinitialise la prise.
    void reset() noexcept;
    [[nodiscard]] JoybusReply answer(std::span<const std::uint8_t> sent);

    // Le son du micro, mono, à `sample_rate`. À donner sans arrêt, du silence s'il
    // n'y a pas de micro.
    void hear(std::span<const std::int16_t> samples);

    // Sans micro, on peut choisir un mot du dictionnaire : il sera « dit » dès que
    // le jeu écoutera.
    void say(std::size_t word) noexcept { chosen_ = word < words_.size() ? static_cast<std::uint32_t>(word) : nothing; }
    [[nodiscard]] std::size_t word_count() const noexcept { return words_.size(); }
    // Vide si l'appareil ne sait pas lire ce mot, ou si le jeu ne l'attend pas en ce
    // moment.
    [[nodiscard]] Pronunciation expected_word(std::size_t word) const;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(region_, phase_, unread_, microphone_open_);
        archive.require(region_ <= VoiceRegion::japanese && phase_ <= Phase::hearing);
        archive(window_, filled_);
        archive.require(filled_ < window_.size());
        archive(recorder_);
        archive.dynamic(words_, most_words);
        archive.dynamic(mask_, mask_size);
        archive(entry_);
        archive.require(entry_ <= Entry::mask);
        archive.dynamic(received_, word_size);
        archive(chosen_, speaking_, results_);
        archive.require(chosen_ == nothing || chosen_ < words_.size());
    }
    // Ce qu'un état compte d'octets au plus.
    static constexpr std::size_t largest_state = 48 * 1024;

private:
    static constexpr std::size_t word_size = 40; // quatre paquets de dix
    static constexpr std::size_t mask_size = (most_words + 15) / 16;
    static constexpr std::size_t result_count = 5;
    static constexpr std::uint32_t nothing = 0xFFFF'FFFF;

    enum class Phase : std::uint8_t {
        powered, // pas encore de dictionnaire
        ready,
        waiting, // d'une voix
        hearing,
    };
    // Ce que contiennent les paquets reçus.
    enum class Entry : std::uint8_t { none, word, mask };

    struct Word {
        std::vector<std::uint16_t> values; // numéros de sons, ou caractères
        template <class Archive>
        void serialize(Archive& archive) { archive.dynamic(values, word_size); }
    };
    struct Result {
        std::uint16_t word = 0x7FFF;
        std::uint16_t deviance = 0; // l'écart avec ce qui a été entendu
        template <class Archive>
        void serialize(Archive& archive) { archive(word, deviance); }
    };
    struct Results {
        std::uint16_t errors = 0, count = 0, level = 0, relative_level = 0, milliseconds = 0;
        std::array<Result, result_count> best{};
        template <class Archive>
        void serialize(Archive& archive) { archive(errors, count, level, relative_level, milliseconds, best); }
    };

    void set_phase(Phase phase) noexcept {
        phase_ = phase;
        unread_ = true;
    }
    [[nodiscard]] JoybusReply mode() noexcept;
    [[nodiscard]] JoybusReply results() const noexcept;
    void receive(std::span<const std::uint8_t> packet);
    void run(std::span<const std::uint8_t> command) noexcept;
    void take_word();

    void tick(const SpeechFrame& frame);
    void recognize();
    void say_chosen() noexcept;
    void report(std::span<const WordMatch> matches) noexcept;

    [[nodiscard]] Pronunciation read_american(std::span<const std::uint16_t> values) const;

    VoiceRegion region_;
    Phase phase_ = Phase::powered;
    bool unread_ = true; // le jeu n'a pas encore lu le nouvel état
    bool microphone_open_ = true;

    std::array<std::int16_t, speech::window> window_{};
    std::uint32_t filled_ = 0;
    SpeechRecorder recorder_;

    std::vector<Word> words_;
    std::vector<std::uint16_t> mask_; // un bit par mot attendu ; vide : tous
    Entry entry_ = Entry::none;
    std::vector<std::uint16_t> received_;

    std::uint32_t chosen_ = nothing;
    std::uint32_t speaking_ = 0; // trames avant la fin du mot choisi
    Results results_;
};

} // namespace ravenemu::n64
