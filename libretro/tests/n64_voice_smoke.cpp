#include <libretro.h>

#include "check.hpp"
#include "n64_program.hpp"
#include "speech_synthesizer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

/**
 * Le micro de RavenN64 par sa seule interface Libretro. Le programme N64 apprend
 * deux mots japonais à l'appareil de la quatrième prise, lui dit d'écouter, puis
 * montre sans fin son état et le mot entendu dans les premiers points de l'image.
 * Le micro du frontend est une voix de synthèse, ou manque.
 */
namespace {

using ravenemu::testing::check;
using namespace ravenemu::n64::testing;

constexpr std::uint32_t commands = 0x2000, answers = 0x2080;

struct Program : N64Program {
    // Un échange, derrière de quoi choisir la prise : trois zéros, pour la quatrième.
    void send(std::vector<std::uint8_t> bytes, std::uint8_t expected, const std::vector<std::uint8_t>& before = {0, 0, 0}) {
        bytes.insert(bytes.begin(), {static_cast<std::uint8_t>(bytes.size()), expected});
        bytes.insert(bytes.begin(), before.begin(), before.end());
        bytes.resize(bytes.size() + expected, 0xFF);
        bytes.resize(63, 0xFE);
        bytes.push_back(1);
        for (std::size_t at = 0; at < 64; at += 4) {
            const std::uint32_t word = (std::uint32_t{bytes[at]} << 24U) | (std::uint32_t{bytes[at + 1]} << 16U) | (std::uint32_t{bytes[at + 2]} << 8U) | bytes[at + 3];
            store(ram, static_cast<int>(commands + at), word);
        }
        exchange(commands, answers);
    }
    void teach(std::uint16_t character, std::uint16_t next) {
        const auto low = [](std::uint16_t value) { return static_cast<std::uint8_t>(value); };
        const auto high = [](std::uint16_t value) { return static_cast<std::uint8_t>(value >> 8U); };
        send({0x0A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, low(character), high(character), low(next), high(next), 0, 0}, 1);
    }
    void show(int offset, int pixel) {
        add(mips::lw(reply, ram, static_cast<int>(answers) + offset));
        add(mips::nop);
        add(mips::sw(reply, pixels, 4 * pixel));
    }
};

std::vector<std::uint8_t> rom(const std::string& code) {
    Program it;
    it.show_picture();
    it.send({0x0C, 0, 0, 2, 0, 2, 0}, 1);
    it.teach(0x82A8, 0x815B); // おー
    it.teach(0x82A2, 0x815B); // いー
    it.send({0x0C, 0, 0, 5, 0, 0, 0}, 1);
    const auto loop = it.code.size();
    it.send({0x0B, 0, 0}, 3);
    it.show(8, 0); // l'état et sa somme de contrôle
    it.send({0x09, 0, 0}, 37);
    it.show(20, 1); // la durée, puis le premier mot
    it.show(12, 2); // les erreurs, puis le nombre de résultats
    it.send({0x01}, 4, {0xFF}); // un octet sans effet
    it.show(4, 3); // les boutons de la première manette
    it.add(mips::beq(0, 0, static_cast<int>(loop) - static_cast<int>(it.code.size()) - 1));
    it.add(mips::nop);
    auto image = build_rom(it.code, code.back());
    std::copy(code.begin(), code.end(), image.begin() + 0x3B);
    return image;
}

std::vector<std::uint32_t> frame;
std::map<std::string, std::string> option_values;
std::set<unsigned> buttons;
std::vector<std::string> messages;
int audio_enabled = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;

// Le micro du frontend.
struct Microphone {
    bool present = false;
    bool open = false, active = false;
    unsigned rate = 0;
    std::vector<std::int16_t> sound;
    std::size_t played = 0;
} microphone;

retro_microphone_t* open_mic(const retro_microphone_params_t* parameters) {
    if (!microphone.present) return nullptr;
    microphone.open = true;
    microphone.rate = parameters->rate;
    return reinterpret_cast<retro_microphone_t*>(&microphone);
}
void close_mic(retro_microphone_t*) { microphone.open = microphone.active = false; }
bool get_params(const retro_microphone_t*, retro_microphone_params_t*) { return true; }
bool set_mic_state(retro_microphone_t*, bool active) { return microphone.active = active, true; }
bool get_mic_state(const retro_microphone_t*) { return microphone.active; }
int read_mic(retro_microphone_t*, std::int16_t* samples, std::size_t count) {
    const std::size_t ready = std::min(count, microphone.sound.size() - microphone.played);
    std::copy_n(microphone.sound.begin() + static_cast<std::ptrdiff_t>(microphone.played), ready, samples);
    microphone.played += ready;
    return ready == 0 ? -1 : static_cast<int>(ready);
}

bool environment(unsigned command, void* value) {
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: messages.emplace_back(static_cast<const retro_message*>(value)->msg); return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *static_cast<int*>(value) = audio_enabled; return true;
    case RETRO_ENVIRONMENT_GET_MICROPHONE_INTERFACE:
        *static_cast<retro_microphone_interface*>(value) = {RETRO_MICROPHONE_INTERFACE_VERSION, open_mic, close_mic, get_params, set_mic_state, get_mic_state, read_mic};
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* variable = static_cast<retro_variable*>(value);
        const auto found = option_values.find(variable->key);
        if (found == option_values.end()) return false;
        variable->value = found->second.c_str();
        return true;
    }
    default: return false;
    }
}
void video(const void* data, unsigned width, unsigned height, std::size_t) {
    const auto* shown = static_cast<const std::uint32_t*>(data);
    frame.assign(shown, shown + std::size_t{width} * height);
}
std::size_t audio(const std::int16_t*, std::size_t frames) { return frames; }
void input_poll() {}
std::int16_t input_state(unsigned port, unsigned device, unsigned, unsigned id) {
    return port == 0 && device == RETRO_DEVICE_JOYPAD && buttons.contains(id) ? 1 : 0;
}

void load(const std::string& code) {
    const auto image = rom(code);
    const retro_game_info info{nullptr, image.data(), image.size(), nullptr};
    messages.clear();
    check(retro_load_game(&info), "jeu chargé");
}
void run(unsigned frames, std::set<unsigned> held = {}) {
    buttons = std::move(held);
    for (unsigned index = 0; index < frames; ++index) retro_run();
}
// Un point garde les trois octets hauts d'un mot de 32 bits.
unsigned mode() { return frame.at(0) >> 16U; }
unsigned heard_word() { return frame.at(1) & 0xFFU; }
unsigned result_count() { return frame.at(2) & 0xFFU; }
bool pad_pressed() { return ((frame.at(3) >> 16U) & 0x0FU) != 0; }

constexpr unsigned waiting = 1, hearing = 5, finished = 0;
const std::vector<std::int16_t>& spoken_ii() {
    static const auto sound = SpeechSynthesizer{}.pause(500).vowel(300, 2250, 3000, 300).pause(1500).samples_with_noise();
    return sound;
}

void microphone_test() {
    microphone = {.present = true, .sound = spoken_ii()};
    load("NPGJ");
    check(microphone.open && microphone.active && microphone.rate == 16'000 && messages.empty(), "le micro du frontend est ouvert");
    run(20);
    check(mode() == waiting, "le jeu écoute");
    run(30);
    check(mode() == hearing, "l'appareil entend une voix");
    // Une trame jouée d'avance ne prend rien au micro.
    const auto played = microphone.played;
    audio_enabled = RETRO_AV_ENABLE_VIDEO;
    std::vector<std::uint8_t> state(retro_serialize_size());
    check(retro_serialize(state.data(), state.size()), "état écrit");
    run(5);
    check(retro_unserialize(state.data(), state.size()) && microphone.played == played, "état relu, et rien de perdu au micro");
    audio_enabled = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
    run(80);
    check(mode() == finished && result_count() == 1 && heard_word() == 1, "le mot est reconnu");
    retro_unload_game();
    check(!microphone.open, "le micro est rendu");
}

void choice_test() {
    microphone = {};
    load("NPGJ");
    check(messages.size() == 1 && messages[0].find("R3") != std::string::npos, "sans micro, le joueur sait quoi faire");
    run(20);
    const std::set<unsigned> hold{RETRO_DEVICE_ID_JOYPAD_R3}, next{RETRO_DEVICE_ID_JOYPAD_R3, RETRO_DEVICE_ID_JOYPAD_RIGHT};
    messages.clear();
    run(2, hold);
    check(messages.size() == 1 && messages[0].find("« oo » (1/2)") != std::string::npos, "le premier mot, écrit comme il se prononce");
    run(3, next);
    check(messages.size() == 2 && messages[1].find("« ii » (2/2)") != std::string::npos, "le suivant");
    check(!pad_pressed() && mode() == waiting, "le jeu ne voit pas la croix");
    run(2, hold);
    run(3, next);
    check(messages.back().find("(1/2)") != std::string::npos, "le dernier mot mène au premier");
    run(2, hold);
    run(3, {RETRO_DEVICE_ID_JOYPAD_R3, RETRO_DEVICE_ID_JOYPAD_LEFT});
    run(3);
    check(mode() == hearing, "relâcher dit le mot");
    run(60, {RETRO_DEVICE_ID_JOYPAD_LEFT});
    check(mode() == finished && result_count() == 1 && heard_word() == 1, "le jeu le reçoit");
    check(pad_pressed(), "la croix est rendue au jeu");
}

void option_test() {
    microphone = {.present = true};
    load("NRTJ");
    run(5);
    check(!microphone.open && mode() == 0xFF, "un autre jeu n'a pas de micro");
    option_values["ravenemu_n64_voice_unit"] = "enabled";
    load("NRTJ");
    run(5);
    check(microphone.open && mode() == waiting, "sauf si on le demande");
    option_values["ravenemu_n64_voice_unit"] = "disabled";
    load("NPGJ");
    run(5);
    check(!microphone.open && mode() == 0xFF, "et on peut s'en passer");
}

} // namespace

int main() {
    try {
        retro_set_environment(environment);
        retro_set_video_refresh(video);
        retro_set_audio_sample_batch(audio);
        retro_set_input_poll(input_poll);
        retro_set_input_state(input_state);
        retro_init();
        microphone_test();
        choice_test();
        option_test();
        retro_unload_game();
        retro_deinit();
    } catch (const std::exception& error) {
        std::cerr << "RavenN64, micro : " << error.what() << '\n';
        return 1;
    }
    std::cout << "RavenN64 voice smoke test passed\n";
    return 0;
}
