#include <libretro.h>

#include "check.hpp"
#include "test_rom.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * RavenN64 par sa seule interface Libretro, comme un frontend le voit, sur une
 * cartouche écrite pour ce test. Son programme montre une image de 32 bits,
 * joue un son constant, et répète :
 * - lire la manette 1 : le premier point affiché est la réponse (boutons, manche
 *   horizontal), le deuxième la même décalée (les deux axes du manche) ;
 * - lancer le moteur du Rumble Pak tant que A est appuyé ;
 * - doubler la largeur de l'image tant que Start est appuyé.
 * Au démarrage, il montre au troisième point un compteur gardé dans la SRAM, et
 * l'augmente de 0x100.
 */
namespace {

using ravenemu::testing::check;
using namespace ravenemu::n64::testing;

constexpr std::uint32_t screen = 0x00100000, commands = 0x2000, answers = 0x2080, sound = 0x3000, save_copy = 0x4000;

// Le programme, et de quoi l'écrire.
struct Program {
    enum Register : unsigned { zero, video, pixels, serial, cartridge, audio, ram, t0, t1, reply, address };
    static constexpr unsigned and_ = 0x24, or_ = 0x25;

    std::vector<std::uint32_t> code;

    void add(std::uint32_t word) { code.push_back(word); }
    void load(unsigned target, std::uint32_t value) {
        add(mips::lui(target, value >> 16U));
        add(mips::ori(target, target, value & 0xFFFFU));
    }
    void store(unsigned base, int offset, std::uint32_t value) {
        load(t0, value);
        add(mips::sw(t0, base, offset));
    }
    // Attend que le bit 0 d'un registre d'état retombe.
    void wait(unsigned base, int offset) {
        add(mips::lw(t0, base, offset));
        add(mips::nop);
        add(mips::immediate(0x0C, t0, t0, 1)); // ANDI
        add(mips::immediate(0x05, 0, t0, -4)); // BNE
        add(mips::nop);
    }
    void exchange(std::uint32_t from, std::uint32_t to) {
        store(serial, 0x00, from);
        store(serial, 0x10, 0x1FC007C0);
        wait(serial, 0x18);
        store(serial, 0x00, to);
        store(serial, 0x04, 0x1FC007C0);
        wait(serial, 0x18);
    }

    void prepare() {
        using namespace mips;
        load(video, 0xA4400000);
        load(pixels, 0xA0000000 + screen);
        load(serial, 0xA4800000);
        load(cartridge, 0xA4600000);
        load(audio, 0xA4500000);
        load(ram, 0xA0000000);
        store(video, 0x04, screen);
        store(video, 0x08, 320);
        store(video, 0x18, 525);
        store(video, 0x1C, 3093);
        store(video, 0x24, 0x006C02EC);
        store(video, 0x28, 0x002501FF);
        store(video, 0x30, 0x200);
        store(video, 0x34, 0x400);
        store(video, 0x00, 0x303);

        // Le compteur de la SRAM.
        store(cartridge, 0x00, save_copy);
        store(cartridge, 0x04, 0x08000000);
        store(cartridge, 0x0C, 7);
        wait(cartridge, 0x10);
        add(lw(t1, ram, save_copy));
        add(sw(t1, pixels, 8));
        add(addiu(t1, t1, 0x100));
        add(sw(t1, ram, save_copy));
        store(cartridge, 0x00, save_copy);
        store(cartridge, 0x04, 0x08000000);
        store(cartridge, 0x08, 7);

        // Un tampon de 256 échantillons constants, à 32 000 Hz.
        load(t1, 0x1000F000);
        load(address, 0xA0000000 + sound);
        load(t0, 0xA0000000 + sound + 0x400);
        add(sw(t1, address, 0));
        add(addiu(address, address, 4));
        add(immediate(0x05, t0, address, -3)); // BNE
        add(nop);
        store(audio, 0x08, 1);
        store(audio, 0x10, 48'681'812 / 32'000 - 1);
    }

    void repeat() {
        using namespace mips;
        // Les échanges avec la manette : ses boutons, puis le moteur (32 octets à
        // l'adresse 0xC000, dont la somme de contrôle est 0x1B).
        const auto block = static_cast<int>(commands);
        store(ram, block + 0x00, 0xFF010401);
        store(ram, block + 0x08, 0xFE000000);
        store(ram, block + 0x3C, 1);
        store(ram, block + 0x40, 0x230103C0);
        store(ram, block + 0x44, 0x1B000000);
        store(ram, block + 0x7C, 1);

        const auto loop = static_cast<int>(code.size());
        store(ram, block + 0x04, 0xFFFFFFFF);
        exchange(commands, answers);
        add(lw(reply, ram, static_cast<int>(answers) + 4));
        add(nop);
        add(sw(reply, pixels, 0));
        add(special(0x00, t0, 0, reply, 16)); // SLL
        add(sw(t0, pixels, 4));
        add(special(0x02, t0, 0, reply, 31)); // SRL : A
        add(special(0x00, t0, 0, t0, 24));    // SLL
        load(t1, 0x00FFFE00);
        add(special(or_, t0, t0, t1));
        add(sw(t0, ram, block + 0x64)); // le dernier octet écrit, puis la fin
        exchange(commands + 0x40, answers);
        add(lui(t1, 0x1000)); // Start
        add(special(and_, t0, reply, t1));
        add(special(0x02, t0, 0, t0, 19)); // SRL : 0x200
        add(addiu(t0, t0, 0x200));
        add(sw(t0, video, 0x30));
        store(audio, 0x00, sound);
        store(audio, 0x04, 0x400);
        add(beq(0, 0, loop - static_cast<int>(code.size()) - 1));
        add(nop);
    }
};

std::vector<std::uint32_t> program() {
    Program it;
    it.prepare();
    it.repeat();
    return it.code;
}

// Ce que le frontend a reçu et ce qu'il répond.
std::vector<std::uint32_t> frame;
unsigned frame_width = 0, frame_height = 0;
std::size_t frame_pitch = 0;
std::vector<std::int16_t> samples;
std::array<bool, 16> held{};
std::array<std::array<int, 2>, 2> sticks{};
std::map<std::string, std::string> option_values;
std::vector<std::string> declared_options;
bool options_changed = false;
int av_flags = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
std::optional<retro_game_geometry> new_geometry;
std::size_t described = 0, ports = 0;
std::string last_message;
std::array<int, 4> motors{};
bool achievements = false;
std::optional<retro_memory_descriptor> system_memory;

bool set_motor(unsigned port, retro_rumble_effect effect, std::uint16_t strength) {
    check(effect == RETRO_RUMBLE_STRONG, "un seul moteur");
    motors.at(port) = strength;
    return true;
}
void log_printf(retro_log_level, const char*, ...) {}
bool environment(unsigned command, void* value) {
    switch (command) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: static_cast<retro_log_callback*>(value)->log = log_printf; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *static_cast<retro_pixel_format*>(value) == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        described = 0;
        for (auto* d = static_cast<const retro_input_descriptor*>(value); d->description; ++d) ++described;
        return true;
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
        ports = 0;
        for (auto* info = static_cast<const retro_controller_info*>(value); info->types; ++info) ++ports;
        return true;
    case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE: static_cast<retro_rumble_interface*>(value)->set_rumble_state = set_motor; return true;
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: achievements = *static_cast<const bool*>(value); return true;
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: {
        const auto& map = *static_cast<const retro_memory_map*>(value);
        check(map.num_descriptors == 1, "une seule zone de mémoire");
        system_memory = map.descriptors[0];
        return true;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE: last_message = static_cast<const retro_message*>(value)->msg; return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *static_cast<int*>(value) = av_flags; return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *static_cast<unsigned*>(value) = 2; return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        for (const auto* option = static_cast<const retro_core_options_v2*>(value)->definitions; option->key; ++option)
            declared_options.emplace_back(option->key);
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* variable = static_cast<retro_variable*>(value);
        const auto found = option_values.find(variable->key);
        if (found == option_values.end()) return false;
        variable->value = found->second.c_str();
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool*>(value) = std::exchange(options_changed, false); return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: new_geometry = *static_cast<const retro_game_geometry*>(value); return true;
    default: return false;
    }
}
void video(const void* data, unsigned width, unsigned height, std::size_t pitch) {
    frame_width = width;
    frame_height = height;
    frame_pitch = pitch;
    const auto* shown = static_cast<const std::uint32_t*>(data);
    frame.assign(shown, shown + std::size_t{width} * height);
}
std::size_t audio(const std::int16_t* data, std::size_t frames) {
    samples.insert(samples.end(), data, data + 2 * frames);
    return frames;
}
void input_poll() {}
std::int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0) return 0;
    if (device == RETRO_DEVICE_JOYPAD) return held.at(id) ? 1 : 0;
    return device == RETRO_DEVICE_ANALOG ? static_cast<std::int16_t>(sticks.at(index).at(id)) : std::int16_t{0};
}

void run(unsigned frames) {
    for (unsigned index = 0; index < frames; ++index) retro_run();
}
std::uint8_t* save_ram() { return static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM)); }
constexpr std::size_t sram_at = 0x800 + 4 * 0x8000;
bool load(const std::vector<std::uint8_t>& rom) {
    retro_game_info game{};
    game.data = rom.data();
    game.size = rom.size();
    return retro_load_game(&game);
}
void set_option(const char* key, const char* value) {
    option_values[key] = value;
    options_changed = true;
}

void metadata_test() {
    retro_system_info system{};
    retro_get_system_info(&system);
    check(std::string{system.library_name} == "RavenN64" && std::string{system.library_version} == RAVENEMU_VERSION, "nom et version");
    check(std::string{system.valid_extensions} == "z64|n64|v64" && !system.need_fullpath, "extensions");
    check(retro_api_version() == RETRO_API_VERSION, "version de l'interface");
    check(declared_options.size() == 6, "six options");
}

void refused_rom_test() {
    check(!load(std::vector<std::uint8_t>(0x2000)), "une image quelconque est refusée");
    check(last_message.find("RavenN64") != std::string::npos, "et le joueur sait pourquoi");
    check(!load({}), "aucune donnée non plus");
    retro_run();
    check(retro_serialize_size() == 0 && save_ram() == nullptr, "rien à faire sans jeu");
}

void picture_and_sound_test() {
    retro_system_av_info info{};
    retro_get_system_av_info(&info);
    check(info.timing.sample_rate == 48'000.0 && std::abs(info.timing.fps - 59.9) < 0.2, "cadences");
    check(info.geometry.max_width == 640 && info.geometry.max_height == 576, "taille maximale");
    check(std::abs(info.geometry.aspect_ratio - 4.0F / 3.0F) < 0.001F, "image en 4/3");
    check(retro_get_region() == RETRO_REGION_NTSC, "région");
    check(described == 4 * 18 + 1 && ports == 4, "commandes des quatre manettes décrites");
    run(5);
    check(frame_width == 320 && frame_height > 200 && frame_pitch == frame_width * 4, "taille de l'image");
    samples.clear();
    run(60);
    check(std::abs(static_cast<int>(samples.size()) - 2 * 48'000) < 400, "une seconde de son");
    check(samples[1000] == 0x1000 && samples[1001] == -0x1000, "les échantillons du jeu");
    av_flags = RETRO_AV_ENABLE_VIDEO;
    samples.clear();
    run(5);
    check(samples.empty(), "pas de son quand le frontend n'en veut pas");
    av_flags |= RETRO_AV_ENABLE_AUDIO;
    run(1);
    check(samples.size() < 2000, "ni de retard à rattraper ensuite");
}

void buttons_test() {
    check(frame[0] == 0 && frame[1] == 0, "rien d'appuyé");
    constexpr std::array<std::pair<unsigned, std::uint32_t>, 14> expected{{
        {RETRO_DEVICE_ID_JOYPAD_B, 0x8000}, {RETRO_DEVICE_ID_JOYPAD_Y, 0x4000}, {RETRO_DEVICE_ID_JOYPAD_L2, 0x2000},
        {RETRO_DEVICE_ID_JOYPAD_START, 0x1000}, {RETRO_DEVICE_ID_JOYPAD_UP, 0x0800}, {RETRO_DEVICE_ID_JOYPAD_DOWN, 0x0400},
        {RETRO_DEVICE_ID_JOYPAD_LEFT, 0x0200}, {RETRO_DEVICE_ID_JOYPAD_RIGHT, 0x0100}, {RETRO_DEVICE_ID_JOYPAD_L, 0x0020},
        {RETRO_DEVICE_ID_JOYPAD_R, 0x0010}, {RETRO_DEVICE_ID_JOYPAD_SELECT, 0x0008}, {RETRO_DEVICE_ID_JOYPAD_A, 0x0004},
        {RETRO_DEVICE_ID_JOYPAD_X, 0x0002}, {RETRO_DEVICE_ID_JOYPAD_R2, 0x0001},
    }};
    for (const auto& [id, button] : expected) {
        held[id] = true;
        run(2);
        check(frame[0] == button << 8U, "chaque bouton à sa place");
        held[id] = false;
    }
    held[RETRO_DEVICE_ID_JOYPAD_LEFT] = held[RETRO_DEVICE_ID_JOYPAD_RIGHT] = true;
    run(2);
    check(frame[0] == 0, "gauche et droite s'annulent");
    held = {};

    sticks[RETRO_DEVICE_INDEX_ANALOG_LEFT] = {0x7FFF, -0x8000};
    run(2);
    check(frame[1] == (80U << 16U | 80U << 8U), "à fond à droite et en haut : (80, 80)");
    sticks[RETRO_DEVICE_INDEX_ANALOG_LEFT] = {-0x4000, 0};
    run(2);
    check(frame[1] >> 16U == static_cast<std::uint8_t>(-40), "à mi-course à gauche : -40");
    sticks = {};
    sticks[RETRO_DEVICE_INDEX_ANALOG_RIGHT] = {0x7000, -0x7000};
    run(2);
    check(frame[0] == 0x0009U << 8U, "le stick droit appuie sur les C");
    sticks = {};

    retro_set_controller_port_device(0, RETRO_DEVICE_NONE);
    run(2);
    check(frame[0] == 0xFFFFFF, "manette débranchée : personne ne répond");
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    run(2);
    check(frame[0] == 0, "rebranchée");
}

void picture_size_test() {
    new_geometry.reset();
    held[RETRO_DEVICE_ID_JOYPAD_START] = true;
    run(3);
    check(frame_width == 640 && frame_pitch == 640 * 4, "image deux fois plus large");
    check(new_geometry && new_geometry->base_width == 640 && std::abs(new_geometry->aspect_ratio - 4.0F / 3.0F) < 0.001F, "annoncée, toujours en 4/3");
    held = {};
    run(3);
    check(frame_width == 320 && new_geometry->base_width == 320, "puis comme avant");
}

void rumble_test() {
    held[RETRO_DEVICE_ID_JOYPAD_B] = true;
    run(3);
    check(motors[0] == 0, "un Controller Pak ne vibre pas");
    set_option("ravenemu_n64_accessory_1", "rumble_pak");
    run(3);
    check(motors[0] == 0xFFFF && motors[1] == 0, "le Rumble Pak vibre, dans cette seule manette");
    held = {};
    run(3);
    check(motors[0] == 0, "et s'arrête");
    held[RETRO_DEVICE_ID_JOYPAD_B] = true;
    run(3);
    set_option("ravenemu_n64_accessory_1", "none");
    run(3);
    check(motors[0] == 0, "retiré, il s'arrête aussi");
    held = {};
    set_option("ravenemu_n64_accessory_1", "controller_pak");
    run(1);
}

void save_test(const std::vector<std::uint8_t>& rom) {
    check(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == sram_at + 0x20000 + 32 && retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 0, "taille de la sauvegarde");
    const auto counter = [] { return frame[2]; };
    check(counter() == 0xFFFFFF, "SRAM neuve");
    const auto* address = save_ram();
    // Le compteur valait 0xFFFFFFFF ; le jeu a ajouté 0x100.
    check(address[sram_at] == 0x00 && address[sram_at + 2] == 0x00 && address[sram_at + 3] == 0xFF, "écrite par le jeu");
    retro_reset();
    run(3);
    check(counter() == 0x000000 && save_ram()[sram_at + 2] == 0x01, "gardée après un redémarrage");
    check(save_ram() == address, "à la même adresse");
    const std::vector<std::uint8_t> file(address, address + retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
    retro_unload_game();
    check(load(rom), "jeu rechargé");
    std::copy(file.begin(), file.end(), save_ram());
    run(3);
    check(counter() == 0x000001, "le fichier du frontend est repris");
}

void state_test() {
    const auto size = retro_serialize_size();
    std::vector<std::uint8_t> state(size);
    check(!retro_serialize(state.data(), size - 1), "tampon trop petit refusé");
    check(retro_serialize(state.data(), size), "état écrit");
    const auto play = [] {
        samples.clear();
        held[RETRO_DEVICE_ID_JOYPAD_Y] = true;
        run(4);
        held = {};
        return std::pair{frame, samples};
    };
    const auto first = play();
    save_ram()[sram_at + 0x100] = 0x12;
    check(retro_unserialize(state.data(), size), "état relu");
    check(retro_serialize_size() == size, "taille constante");
    check(save_ram()[sram_at + 0x100] == 0xFF, "la sauvegarde de l'état revient aussi");
    check(play() == first, "même suite, image et son");

    save_ram()[sram_at + 0x100] = 0x34;
    auto damaged = state;
    damaged.resize(damaged.size() / 3);
    check(!retro_unserialize(damaged.data(), damaged.size()), "état tronqué refusé");
    damaged = state;
    damaged[8 + 40] = 1; // la date courante, première valeur de la console
    check(!retro_unserialize(damaged.data(), damaged.size()), "état abîmé refusé");
    check(save_ram()[sram_at + 0x100] == 0x34, "sans toucher à la sauvegarde");
    run(2);
    check(frame[0] == 0 && frame_width == 320, "et le jeu continue");
}

// L'octet `address` de la console, là où RetroAchievements le cherche.
std::uint8_t achievement_byte(std::uint32_t address) { return static_cast<const std::uint8_t*>(system_memory->ptr)[address ^ 3U]; }

void achievements_test() {
    check(achievements && system_memory && system_memory->flags == RETRO_MEMDESC_SYSTEM_RAM, "RetroAchievements annoncé");
    check(system_memory->start == 0x80000000 && system_memory->len == 0x800000 && system_memory->offset == 0, "la mémoire centrale, à son adresse");
    run(2);
    // Le tampon de son : deux échantillons de 16 bits, 0x1000 et 0xF000.
    check(achievement_byte(sound) == 0x10 && achievement_byte(sound + 1) == 0 && achievement_byte(sound + 2) == 0xF0, "par mots retournés");
    held[RETRO_DEVICE_ID_JOYPAD_B] = true;
    run(2);
    check(achievement_byte(screen) == 0x80, "refaite à chaque trame");
    held = {};
    run(2);
    check(achievement_byte(screen) == 0, "encore");
}

void cheat_test() {
    // Un point que le jeu ne dessine pas.
    constexpr std::size_t point = 10;
    retro_cheat_set(0, true, "81100028 1234+8110002A 5600");
    run(1);
    check(frame[point] == 0, "le code s'applique après la trame");
    run(1);
    check(frame[point] == 0x123456, "puis se voit");
    retro_cheat_reset();
    retro_cheat_set(1, true, "8910002C ABCD");
    run(2);
    check(frame[point + 1] == 0, "le bouton GameShark n'est pas appuyé");
    held[RETRO_DEVICE_ID_JOYPAD_L3] = true;
    run(2);
    check(frame[point + 1] == 0xABCD00, "il l'est");
    held = {};
    last_message.clear();
    retro_cheat_set(2, true, "GAGNER");
    check(last_message.find("code de triche 3") != std::string::npos, "un code refusé dit pourquoi");
    retro_cheat_set(1, false, nullptr);
    retro_cheat_reset();
}

void pal_test() {
    check(load(build_rom(program(), 'P')), "jeu européen");
    retro_system_av_info info{};
    retro_get_system_av_info(&info);
    check(std::abs(info.timing.fps - 50.0) < 0.2 && retro_get_region() == RETRO_REGION_PAL, "50 images par seconde");
    // Sans Expansion Pak, la console a moitié moins de mémoire, et ses états aussi.
    const auto large = retro_serialize_size();
    set_option("ravenemu_n64_expansion_pak", "disabled");
    check(load(build_rom(program(), 'P')) && retro_serialize_size() < large, "sans Expansion Pak");
    check(system_memory->len == 0x400000, "la carte mémoire non plus n'a que 4 Mio");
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
        metadata_test();
        refused_rom_test();
        const auto rom = build_rom(program());
        check(load(rom), "jeu accepté");
        picture_and_sound_test();
        buttons_test();
        picture_size_test();
        rumble_test();
        save_test(rom);
        state_test();
        achievements_test();
        cheat_test();
        pal_test();
        retro_unload_game();
        retro_deinit();
    } catch (const std::exception& error) {
        std::cerr << "RavenN64 : " << error.what() << '\n';
        return 1;
    }
    std::cout << "RavenN64 Libretro smoke test passed\n";
    return 0;
}
