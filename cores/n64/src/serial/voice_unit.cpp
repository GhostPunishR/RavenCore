#include "serial/voice_unit.hpp"

#include "serial/joybus_checksum.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

// Le protocole vient d'échanges relevés sur de vrais appareils : voir
// docs/n64_plan.md. Tous les nombres de 16 bits y sont petit-boutistes.
namespace ravenemu::n64 {
namespace {

enum class Command : std::uint8_t {
    identify = 0x00,
    read_results = 0x09,
    write_dictionary = 0x0A,
    read_mode = 0x0B,
    run = 0x0C,
    configure = 0x0D,
    reset = 0xFF,
};
constexpr std::size_t address_size = 2; // toujours 0, sauf pour `configure`
constexpr std::size_t packet_size = 20;
constexpr std::size_t command_size = 4;

// `configure` : ces adresses ouvrent et coupent le micro ; les autres servent au
// démarrage.
constexpr std::uint32_t open_microphone = 0x0800;
constexpr std::uint32_t close_microphone = 0x0000;

// `run` : une opération, ou 0 et une action.
constexpr std::uint8_t clear_dictionary = 2;
constexpr std::uint8_t listen = 5;
constexpr std::uint8_t action_initialize = 1;
constexpr std::uint8_t action_cancel = 7;

// Dans le dictionnaire, ce qui annonce un mot, ou le masque des mots attendus.
constexpr std::uint16_t word_marker = 3;
constexpr std::uint16_t mask_marker = 4;

constexpr std::uint16_t no_match = 0x4000;
constexpr std::uint16_t too_noisy = 0x8000;
constexpr std::uint16_t refused_deviance = 1600;
constexpr std::uint16_t close_deviance = 100; // du meilleur : les autres possibles
constexpr unsigned noisy_level = 400;

constexpr unsigned frame_milliseconds = 16;
constexpr std::uint32_t chosen_word_frames = 32;
constexpr std::size_t shortest_word = 5; // trames : moins, c'est un choc

// L'écart que rend l'appareil : de 400 à 1200 pour un mot bien dit, plus de 1600
// pour ce qui n'en est pas un.
std::uint16_t deviance_of(float distance) noexcept {
    return static_cast<std::uint16_t>(std::clamp(std::round(2600.0F * (distance - 0.235F)), 0.0F, 32766.0F));
}

std::uint16_t word_at(std::span<const std::uint8_t> bytes, std::size_t index) noexcept {
    return static_cast<std::uint16_t>(bytes[2 * index] | (bytes[2 * index + 1] << 8U));
}

} // namespace

void VoiceUnit::reset() noexcept {
    set_phase(Phase::powered);
    recorder_.stop();
    microphone_open_ = true;
    entry_ = Entry::none;
    chosen_ = nothing;
}

JoybusReply VoiceUnit::answer(std::span<const std::uint8_t> sent) {
    const auto command = static_cast<Command>(sent[0]);
    if (command == Command::reset) reset();
    if (command == Command::identify || command == Command::reset) return {0x00, 0x01, static_cast<std::uint8_t>(unread_ ? 0 : 1)};
    if (sent.size() < 1 + address_size) return {};
    const auto data = sent.subspan(1 + address_size);
    switch (command) {
    case Command::read_results: return results();
    case Command::read_mode: return mode();
    case Command::write_dictionary:
        if (data.size() < packet_size) return {};
        receive(data.first(packet_size));
        return {joybus_data_checksum(data.first(packet_size))};
    case Command::run:
        if (data.size() < command_size) return {};
        run(data.first(command_size));
        return {joybus_data_checksum(data.first(command_size))};
    case Command::configure: {
        const std::uint32_t address = ((static_cast<std::uint32_t>(sent[1]) << 8U) | sent[2]) & joybus_block_mask;
        if (address == open_microphone) microphone_open_ = true;
        if (address == close_microphone) microphone_open_ = false;
        return {0x00};
    }
    default: return {};
    }
}

JoybusReply VoiceUnit::mode() noexcept {
    unread_ = false;
    std::uint8_t value = 0;
    // À l'allumage, c'est à cela que le jeu distingue les deux appareils.
    if (phase_ == Phase::powered && region_ == VoiceRegion::american) value = 1;
    if (phase_ == Phase::waiting) value = 1;
    if (phase_ == Phase::hearing) value = 5;
    const std::array<std::uint8_t, 2> bytes{value, 0};
    return {bytes[0], bytes[1], joybus_data_checksum(bytes)};
}

JoybusReply VoiceUnit::results() const noexcept {
    JoybusReply reply;
    const auto add = [&reply](std::uint16_t value) {
        reply.bytes[reply.length++] = static_cast<std::uint8_t>(value);
        reply.bytes[reply.length++] = static_cast<std::uint8_t>(value >> 8U);
    };
    for (const std::uint16_t value : {std::uint16_t{0x0080}, std::uint16_t{0x000F}, results_.errors, results_.count, results_.level,
                                      results_.relative_level, results_.milliseconds})
        add(value);
    for (const auto& result : results_.best) {
        add(result.word);
        add(result.deviance);
    }
    add(0x0040);
    reply.bytes[reply.length] = joybus_data_checksum(reply.view());
    ++reply.length;
    return reply;
}

void VoiceUnit::run(std::span<const std::uint8_t> command) noexcept {
    const auto operation = command[0], argument = command[2];
    unread_ = true;
    if (operation == clear_dictionary) {
        words_.clear();
        mask_.clear();
        entry_ = Entry::none;
        chosen_ = nothing;
        recorder_.stop();
        set_phase(Phase::ready);
    } else if (operation == listen) {
        results_ = {};
        recorder_.start();
        set_phase(Phase::waiting);
    } else if (operation == 0 && argument == action_initialize) {
        reset();
    } else if (operation == 0 && argument == action_cancel) {
        recorder_.stop();
        set_phase(Phase::ready);
    }
}

// Un mot, ou le masque, est rangé à droite d'un ou de plusieurs paquets de dix
// nombres, derrière son marqueur ; des zéros remplissent le début.
void VoiceUnit::receive(std::span<const std::uint8_t> packet) {
    unread_ = true;
    const std::size_t count = packet.size() / 2;
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = word_at(packet, i);
        if (entry_ == Entry::none) {
            if (value == word_marker) entry_ = Entry::word;
            if (value == mask_marker) entry_ = Entry::mask;
            received_.clear();
        } else if (received_.size() < word_size && (entry_ == Entry::mask || value != 0)) {
            received_.push_back(value);
        }
    }
    if (entry_ == Entry::word && !received_.empty() && word_at(packet, count - 1) == 0) take_word();
    if (entry_ == Entry::mask && received_.size() >= (words_.size() + 15) / 16) {
        received_.resize(std::min(received_.size(), mask_size));
        mask_ = received_;
        entry_ = Entry::none;
    }
}

void VoiceUnit::take_word() {
    if (words_.size() < most_words) words_.push_back({received_});
    entry_ = Entry::none;
}

// Un mot américain : sa durée en trames, le nombre de sons, les sons, puis une
// somme qui annule tout le reste.
Pronunciation VoiceUnit::read_american(std::span<const std::uint16_t> values) const {
    if (values.size() < 4 || values[1] != values.size() - 3) return {};
    if ((std::accumulate(values.begin(), values.end(), 0U) & 0xFFFFU) != 0) return {};
    return from_sound_codes(values.subspan(2, values[1]));
}

Pronunciation VoiceUnit::expected_word(std::size_t word) const {
    if (word >= words_.size()) return {};
    if (word / 16 < mask_.size() && (static_cast<unsigned>(mask_[word / 16]) >> (word % 16) & 1U) == 0) return {};
    const auto& values = words_[word].values;
    return region_ == VoiceRegion::american ? read_american(values) : from_kana(values);
}

void VoiceUnit::hear(std::span<const std::int16_t> samples) {
    for (const auto sample : samples) {
        window_[filled_++] = sample;
        if (filled_ < window_.size()) continue;
        tick(speech::analyze(window_));
        std::copy(window_.begin() + speech::hop, window_.end(), window_.begin());
        filled_ = static_cast<std::uint32_t>(window_.size() - speech::hop);
    }
}

void VoiceUnit::tick(const SpeechFrame& frame) {
    recorder_.hear(frame, microphone_open_);
    if (phase_ == Phase::waiting) {
        const bool chosen = chosen_ != nothing && microphone_open_;
        if (chosen) recorder_.stop();
        speaking_ = chosen ? chosen_word_frames : 0;
        if (chosen || recorder_.speaking()) set_phase(Phase::hearing);
    } else if (phase_ == Phase::hearing && speaking_ > 0) {
        if (--speaking_ == 0) say_chosen();
    } else if (phase_ == Phase::hearing && recorder_.finished()) {
        recognize();
    }
}

void VoiceUnit::say_chosen() noexcept {
    results_ = {.level = 1500, .relative_level = 1900, .milliseconds = chosen_word_frames * frame_milliseconds};
    const std::array match{WordMatch{chosen_, 0.4F}};
    report(match);
    chosen_ = nothing;
    set_phase(Phase::ready);
}

void VoiceUnit::recognize() {
    const auto speech = recorder_.speech();
    unsigned loudest = 0;
    for (const auto& frame : speech) loudest = std::max<unsigned>(loudest, frame.level);
    // Une voix qui dépasse à peine le bruit (SpeechRecorder) n'a pas de relief.
    const unsigned background = std::min(recorder_.background() + 12, loudest);
    results_ = {};
    results_.milliseconds = static_cast<std::uint16_t>(speech.size() * frame_milliseconds);
    // Les échelles de l'appareil ne sont pas connues : une voix ordinaire y donne
    // environ 1500, et 1900 une fois comparée au bruit.
    results_.level = static_cast<std::uint16_t>(loudest * 10);
    results_.relative_level = static_cast<std::uint16_t>((loudest - background) * 25);
    if (results_.relative_level < noisy_level) results_.errors |= too_noisy;
    std::vector<Pronunciation> expected;
    expected.reserve(words_.size());
    for (std::size_t word = 0; word < words_.size(); ++word) expected.push_back(expected_word(word));
    report(speech.size() < shortest_word ? std::vector<WordMatch>{} : match_words(speech, expected));
    recorder_.stop();
    set_phase(Phase::ready);
}

void VoiceUnit::report(std::span<const WordMatch> matches) noexcept {
    const std::size_t kept = std::min(matches.size(), result_count);
    for (std::size_t i = 0; i < kept; ++i) {
        const auto deviance = deviance_of(matches[i].distance);
        results_.best[i] = {static_cast<std::uint16_t>(matches[i].word), deviance};
        if (deviance <= std::min<unsigned>(refused_deviance, results_.best[0].deviance + close_deviance)) ++results_.count;
    }
    if (results_.count == 0) results_.errors |= no_match;
}

} // namespace ravenemu::n64
