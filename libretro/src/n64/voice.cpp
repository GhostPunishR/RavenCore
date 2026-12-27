#include "n64/voice.hpp"

#include "common/frontend.hpp"
#include "n64/options.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

namespace ravenemu::libretro {

namespace {

namespace n64 = ravenemu::n64;

// « Hey You, Pikachu! », son original japonais et « Densha de Go! 64 ».
constexpr std::array<std::string_view, 3> voice_games{"NPGE", "NPGJ", "ND6J"};

constexpr unsigned choose_key = RETRO_DEVICE_ID_JOYPAD_R3;
struct Direction { unsigned id; int step; };
constexpr std::array directions{Direction{RETRO_DEVICE_ID_JOYPAD_LEFT, -1}, Direction{RETRO_DEVICE_ID_JOYPAD_RIGHT, 1},
                                Direction{RETRO_DEVICE_ID_JOYPAD_UP, -10}, Direction{RETRO_DEVICE_ID_JOYPAD_DOWN, 10}};
// En trames : une direction tenue se répète.
constexpr unsigned repeat_after = 24, repeat_every = 6;

bool pressed(unsigned id) { return input_cb && input_cb(0, RETRO_DEVICE_JOYPAD, 0, id) != 0; }

} // namespace

bool N64Voice::wanted(const n64::Rom& rom) {
    const auto setting = n64_options::voice_unit();
    if (setting == n64_options::VoiceUnit::automatic) return std::ranges::find(voice_games, rom.header().game_code) != voice_games.end();
    return setting == n64_options::VoiceUnit::present;
}

void N64Voice::plug(n64::Machine& machine) {
    const auto& rom = *machine.rom();
    if (!wanted(rom)) {
        machine.unplug_voice_unit(port);
        close();
        return;
    }
    machine.plug_voice_unit(port, rom.header().game_code.ends_with('J') ? n64::VoiceRegion::japanese : n64::VoiceRegion::american);
    open();
}

void N64Voice::open() {
    if (opened_) return;
    opened_ = true;
    microphones_ = {};
    microphones_.interface_version = RETRO_MICROPHONE_INTERFACE_VERSION;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_MICROPHONE_INTERFACE, &microphones_) && microphones_.open_mic) {
        const retro_microphone_params_t parameters{n64::VoiceUnit::sample_rate};
        microphone_ = microphones_.open_mic(&parameters);
        if (microphone_ && !microphones_.set_mic_state(microphone_, true)) {
            microphones_.close_mic(microphone_);
            microphone_ = nullptr;
        }
    }
    if (!microphone_) show_message(std::string{core_name()} + " : pas de micro. Tenir R3 et chercher un mot avec la croix.");
    log_line(RETRO_LOG_INFO, microphone_ ? "micro ouvert" : "pas de micro : les mots se choisissent avec R3 et la croix");
}

void N64Voice::close() noexcept {
    if (microphone_) microphones_.close_mic(microphone_);
    microphone_ = nullptr;
    opened_ = false;
    choosing_ = false;
}

void N64Voice::update(n64::Machine& machine) {
    auto* unit = machine.voice_unit(port);
    if (!unit) return;
    choose(*unit);
    listen(*unit, machine.field_rate());
}

// L'appareil reçoit toujours le son d'une trame, pour que son temps avance avec
// celui du jeu : du silence s'il en manque.
void N64Voice::listen(n64::VoiceUnit& unit, double field_rate) {
    owed_ += n64::VoiceUnit::sample_rate / field_rate;
    const auto count = static_cast<std::size_t>(owed_);
    owed_ -= static_cast<double>(count);
    // Une trame jouée d'avance sera rejouée : elle ne prend rien au micro.
    const bool real = (wanted_av() & RETRO_AV_ENABLE_AUDIO) != 0;
    if (real || samples_.size() != count) {
        samples_.assign(count, 0);
        const int read = real && microphone_ ? microphones_.read_mic(microphone_, samples_.data(), count) : 0;
        std::fill(samples_.begin() + std::clamp<std::ptrdiff_t>(read, 0, static_cast<std::ptrdiff_t>(count)), samples_.end(), std::int16_t{0});
    }
    unit.hear(samples_);
}

void N64Voice::choose(n64::VoiceUnit& unit) {
    const bool held = pressed(choose_key) && unit.word_count() > 0;
    if (choosing_ && !held && !unit.expected_word(word_).empty()) unit.say(word_);
    const bool begins = held && !choosing_;
    choosing_ = held;
    if (!held) return;
    unsigned direction = 0;
    int step = 0;
    for (const auto& candidate : directions) {
        if (!pressed(candidate.id)) continue;
        direction = candidate.id + 1;
        step = candidate.step;
    }
    held_frames_ = direction == held_direction_ ? held_frames_ + 1 : 0;
    held_direction_ = direction;
    const bool repeats = held_frames_ >= repeat_after && held_frames_ % repeat_every == 0;
    if (begins) move(unit, 0);
    else if (step != 0 && (held_frames_ == 0 || repeats)) move(unit, step);
}

// Avance parmi les mots que le jeu attend, et montre celui qu'on a trouvé.
void N64Voice::move(const n64::VoiceUnit& unit, int step) {
    const std::size_t count = unit.word_count();
    word_ = std::min(word_, count - 1);
    std::vector<std::size_t> expected;
    std::size_t place = 0;
    for (std::size_t word = 0; word < count; ++word) {
        if (unit.expected_word(word).empty()) continue;
        if (word < word_) place = expected.size() + 1;
        expected.push_back(word);
    }
    if (expected.empty()) return;
    const auto size = static_cast<std::ptrdiff_t>(expected.size());
    const auto target = (static_cast<std::ptrdiff_t>(place) + step) % size;
    const auto index = static_cast<std::size_t>(target < 0 ? target + size : target);
    word_ = expected[index];
    show_message("Micro : « " + spelling(unit.expected_word(word_)) + " » (" + std::to_string(index + 1) + "/" + std::to_string(size) + ")");
}

} // namespace ravenemu::libretro
