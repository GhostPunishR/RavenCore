#include <libretro.h>

#include "check.hpp"
#include "n3ds_program.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * Raven3DS par sa seule interface Libretro, comme un frontend le voit, sur un
 * programme écrit pour ce test (n3ds_program.hpp) : image, son, commandes, stylet,
 * réglages, sauvegarde, états instantanés, codes de triche, mémoire du jeu, arrêt,
 * redémarrage et relance.
 */
namespace {

using ravenemu::testing::check;
using ravenemu::n3ds::testing::test_file;

// Le frontend simulé.
std::vector<retro_input_descriptor> descriptors;
std::string last_message;
int av_flags = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
std::vector<std::uint32_t> frame;
unsigned frame_width = 0, frame_height = 0;
std::size_t audio_frames = 0;
std::size_t loud_frames = 0;
std::array<bool, 16> held{};
int stick_x = 0, stick_y = 0;
int right_x = 0, right_y = 0;  // stick droit
struct Pointer { bool pressed; int x, y; };
Pointer pointer{};
std::vector<std::string> declared_options;
std::map<std::string, std::string> option_values;
bool options_changed = false;
std::optional<retro_game_geometry> new_geometry;
bool achievements_supported = false;
std::vector<retro_memory_descriptor> memory_map;

bool environment(unsigned command, void* value) {
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *static_cast<retro_pixel_format*>(value) == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        descriptors.clear();
        for (auto* d = static_cast<const retro_input_descriptor*>(value); d->description; ++d) descriptors.push_back(*d);
        return true;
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
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: achievements_supported = *static_cast<const bool*>(value); return true;
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: {
        const auto& map = *static_cast<const retro_memory_map*>(value);
        memory_map.assign(map.descriptors, map.descriptors + map.num_descriptors);
        return true;
    }
    default: return false;
    }
}
void video(const void* data, unsigned width, unsigned height, std::size_t) {
    frame_width = width;
    frame_height = height;
    const auto* pixels = static_cast<const std::uint32_t*>(data);
    frame.assign(pixels, pixels + std::size_t{width} * height);
}
std::size_t audio(const std::int16_t* samples, std::size_t frames) {
    audio_frames += frames;
    for (std::size_t index = 0; index < frames; ++index) {
        const auto left = samples[2 * index], right = samples[2 * index + 1];
        if (left == 0x1000 && right == 0x800) ++loud_frames;
        else check(left == 0 && right == 0, "le son du programme, ou du silence");
    }
    return frames;
}
void input_poll() {}
std::int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0 || (index != 0 && device != RETRO_DEVICE_ANALOG)) return 0;
    switch (device) {
    case RETRO_DEVICE_JOYPAD: return id < held.size() && held[id] ? 1 : 0;
    case RETRO_DEVICE_ANALOG:
        if (index == RETRO_DEVICE_INDEX_ANALOG_RIGHT) return static_cast<std::int16_t>(id == RETRO_DEVICE_ID_ANALOG_X ? right_x : right_y);
        return static_cast<std::int16_t>(id == RETRO_DEVICE_ID_ANALOG_X ? stick_x : stick_y);
    case RETRO_DEVICE_POINTER:
        if (id == RETRO_DEVICE_ID_POINTER_PRESSED) return pointer.pressed ? 1 : 0;
        return static_cast<std::int16_t>(id == RETRO_DEVICE_ID_POINTER_X ? pointer.x : pointer.y);
    default: return 0;
    }
}

int pointer_at(unsigned pixel, unsigned size) { return static_cast<int>(((2 * pixel + 1) * 0x10000U) / (2 * size)) - 0x8000; }

// Ce que le programme montre, l'écran du bas étant sous l'autre.
enum Shown : unsigned { count, settings, buttons, circle_x, circle_y, touch_x, touch_y, touched, second_stick, accessory_buttons };
unsigned shown(Shown point) { return frame.at(479 * 400 + 40 + point); }
void run(unsigned frames) {
    for (unsigned index = 0; index < frames; ++index) retro_run();
}

// Un dossier à soi : deux essais lancés en même temps s'effaceraient leur fichier.
const auto directory = std::filesystem::temp_directory_path() / ("raven3ds_smoke_é" + std::to_string(std::random_device{}()));
bool load(const std::vector<std::uint8_t>& bytes) {
    const auto path = directory / "essai.3dsx";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    const auto name = path.u8string();
    const std::string utf8{name.begin(), name.end()};
    retro_game_info game{};
    game.path = utf8.c_str();
    return retro_load_game(&game);
}
std::uint8_t* save_ram() { return static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM)); }
std::vector<std::uint8_t> save_file() { return {save_ram(), save_ram() + retro_get_memory_size(RETRO_MEMORY_SAVE_RAM)}; }

void metadata_test() {
    retro_system_info system{};
    retro_get_system_info(&system);
    check(retro_api_version() == RETRO_API_VERSION && std::string(system.library_name) == "Raven3DS" &&
              std::string(system.library_version) == RAVENEMU_VERSION && std::string(system.valid_extensions) == "3dsx|3ds|cci|cxi" &&
              system.need_fullpath,
          "nom, version, extensions, et le fichier lu par son chemin");
    retro_system_av_info av{};
    retro_get_system_av_info(&av);
    check(av.geometry.base_width == 400 && av.geometry.base_height == 480 && av.geometry.max_width == 720 && av.geometry.max_height == 480,
          "les deux écrans l'un sous l'autre");
    check(std::abs(av.timing.fps - 59.83) < 0.01 && std::abs(av.timing.sample_rate - 32'728.5) < 0.1, "débits");
    for (const auto* key : {"ravenemu_n3ds_screen_layout", "ravenemu_n3ds_language", "ravenemu_n3ds_region", "ravenemu_n3ds_processor",
                            "ravenemu_n3ds_circle_pad_pro"})
        check(std::find(declared_options.begin(), declared_options.end(), key) != declared_options.end(), "options déclarées");
    check(retro_serialize_size() == 0 && !retro_serialize(nullptr, 0) && !retro_unserialize(nullptr, 0), "sans jeu, pas d'état");
    check(!save_ram() && retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0, "sans jeu, pas de sauvegarde");
}

void refused_test() {
    check(!retro_load_game(nullptr), "aucun jeu");
    retro_game_info missing{};
    missing.path = "/un/fichier/absent.3ds";
    check(!retro_load_game(&missing) && last_message.find("illisible") != std::string::npos, "fichier absent");
    check(!load({}) && !load(std::vector<std::uint8_t>(0x400, 0x42)) && last_message.find("Format 3DS inconnu") != std::string::npos, "format inconnu");
    auto truncated = test_file();
    truncated.resize(truncated.size() / 2);
    check(!load(truncated) && !save_ram(), "fichier tronqué");
}

void picture_and_sound_test() {
    check(load(test_file()), "programme chargé");
    check(descriptors.size() == 21, "quatorze boutons, les deux sticks et le stylet décrits");
    audio_frames = loud_frames = 0;
    run(4);
    check(frame_width == 400 && frame_height == 480 && frame.at(239 * 400) == 0x12'3456, "écran du haut");
    check(frame.at(479 * 400 + 39) == 0 && shown(count) == 1, "écran du bas, centré ; première partie");
    // Une trame de silence d'avance, puis le son dès que le programme l'a demandé.
    check(audio_frames == 4 * 547 && loud_frames == 4 * 547 - 160, "le son du programme, au bon débit");
    av_flags = RETRO_AV_ENABLE_VIDEO;
    run(1);
    check(audio_frames == 4 * 547, "son refusé par le frontend");
    av_flags |= RETRO_AV_ENABLE_AUDIO;
}

void controls_test() {
    const auto press = [](std::initializer_list<unsigned> ids) {
        for (const auto id : ids) held[id] = true;
        run(2);
        held = {};
        return shown(buttons);
    };
    // Dans l'ordre des bits de la console.
    constexpr std::array<unsigned, 12> keys{RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_SELECT, RETRO_DEVICE_ID_JOYPAD_START,
                              RETRO_DEVICE_ID_JOYPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN,
                              RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y};
    for (unsigned bit = 0; bit < keys.size(); ++bit) check(press({keys[bit]}) == 1U << bit, "un bouton à la fois");
    check(press({RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_UP}) == 1U << 6U, "directions opposées");

    const auto push = [](int x, int y) {
        stick_x = x;
        stick_y = y;
        run(2);
        stick_x = stick_y = 0;
        return std::pair{static_cast<std::int16_t>(shown(circle_x)), static_cast<std::int16_t>(shown(circle_y))};
    };
    check(push(0x7fff, 0) == std::pair<std::int16_t, std::int16_t>{156, 0}, "stick à droite");
    check(push(0, 0x7fff) == std::pair<std::int16_t, std::int16_t>{0, -156}, "stick vers le bas");
    check(push(-0x7fff, -0x7fff) == std::pair<std::int16_t, std::int16_t>{-110, 110}, "coin d'un carré : ramené sur le cercle");
}

void accessory_test() {
    const auto position = [] { return std::pair{static_cast<int>(shown(second_stick) & 0xfffU) - 0x800, static_cast<int>(shown(second_stick) >> 12U) - 0x800}; };
    check(load(test_file()), "programme chargé");
    run(4);
    check(position() == std::pair{0, 0} && shown(accessory_buttons) == 0xff, "Circle Pad Pro branché, au repos");
    right_x = 0x7fff;
    held[RETRO_DEVICE_ID_JOYPAD_L2] = true;
    run(2);
    check(position() == std::pair{156 * 8, 0} && shown(accessory_buttons) == 0xdf, "stick droit à droite, ZL");
    check(shown(circle_x) == 0 && shown(buttons) == 0, "que la console elle-même n'a pas");
    right_x = 0;
    right_y = 0x7fff;
    held = {};
    held[RETRO_DEVICE_ID_JOYPAD_R2] = true;
    run(2);
    check(position() == std::pair{0, -156 * 8} && shown(accessory_buttons) == 0xbf, "stick droit vers le bas, ZR");
    right_y = 0;
    held = {};

    option_values["ravenemu_n3ds_circle_pad_pro"] = "absent";
    retro_reset();
    run(4);
    check(shown(second_stick) == 0 && shown(accessory_buttons) == 0, "accessoire absent : rien ne répond");
    option_values.clear();
    retro_unload_game();
}

void touch_and_layout_test() {
    pointer = {true, pointer_at(40 + 123, 400), pointer_at(240 + 45, 480)};
    run(2);
    check(shown(touched) == 1 && shown(touch_x) == 123 && shown(touch_y) == 45, "stylet posé");
    pointer.y = pointer_at(45, 480);
    run(2);
    check(shown(touched) == 0, "pointeur sur l'écran du haut : rien");
    pointer = {};

    option_values["ravenemu_n3ds_screen_layout"] = "left_right";
    options_changed = true;
    run(1);
    check(frame_width == 720 && frame_height == 240 && new_geometry && new_geometry->base_width == 720 && frame.at(239 * 720 + 400) == 1,
          "écrans côte à côte, appliqué en jeu");
    option_values.clear();
    options_changed = true;
    run(1);
    check(frame_width == 400 && frame_height == 480, "retour à la disposition d'origine");
}

void save_test() {
    const auto first = save_file();
    check(first.size() == std::size_t{8} << 20U && first[0] != 0, "sauvegarde gardée");
    retro_reset();
    run(3);
    check(shown(count) == 2, "redémarrage : la sauvegarde reste");
    const auto second = save_file();
    check(second != first, "et change");
    retro_unload_game();

    check(load(test_file()) && save_file() == std::vector<std::uint8_t>(first.size()), "jeu rouvert : rien avant le frontend");
    std::copy(second.begin(), second.end(), save_ram());
    run(3);
    check(shown(count) == 3, "la partie suivante la retrouve");
    retro_unload_game();

    // Abîmée : le jeu commence sans elle, et le joueur le sait.
    check(load(test_file()), "jeu rouvert");
    std::copy(second.begin(), second.end(), save_ram());
    save_ram()[6] ^= 0xffU;
    last_message.clear();
    run(3);
    check(last_message.find("sauvegarde illisible") != std::string::npos && shown(count) == 1, "sauvegarde abîmée");
    retro_unload_game();
    check(load(test_file()), "jeu rouvert");
    std::fill_n(save_ram(), 4, std::uint8_t{0xff});
    last_message.clear();
    run(1);
    check(last_message.find("sauvegarde illisible") != std::string::npos, "longueur impossible");
    retro_unload_game();
}

void state_test() {
    check(load(test_file()), "programme chargé");
    run(4);
    const auto size = retro_serialize_size();
    std::vector<std::uint8_t> state(size);
    check(size > (std::size_t{64} << 20U) && retro_serialize(state.data(), size), "état pris");
    check(!retro_serialize(state.data(), size - 1) && !retro_serialize(nullptr, size), "tampon trop petit, ou absent");
    const auto first = save_file();

    // Une autre partie commence ; l'état ramène la première et sa sauvegarde.
    retro_reset();
    run(3);
    check(shown(count) == 2 && save_file() != first, "deuxième partie");
    check(retro_serialize_size() == size && retro_unserialize(state.data(), size), "état repris");
    check(save_file() == first, "sauvegarde de l'état donnée au frontend");
    held[RETRO_DEVICE_ID_JOYPAD_A] = true;
    loud_frames = 0;
    run(2);
    held = {};
    check(shown(count) == 1 && shown(buttons) == 1 && loud_frames == 2 * 547, "la première partie continue, son compris");

    // Un état abîmé ou d'un autre programme est refusé sans toucher à la partie.
    // Dans l'ordre : le paquet, la longueur, la signature, la version et l'empreinte du programme.
    for (const std::size_t at : {std::size_t{0}, std::size_t{6}, std::size_t{8}, std::size_t{12}, std::size_t{20}}) {
        auto damaged = state;
        damaged[at] ^= 0xffU;
        check(!retro_unserialize(damaged.data(), size), "état abîmé");
    }
    check(!retro_unserialize(state.data(), 100) && !retro_unserialize(state.data(), 0) && !retro_unserialize(nullptr, size), "état tronqué");
    run(2);
    check(shown(count) == 1 && shown(buttons) == 0, "la partie continue");
    retro_unload_game();
    check(load(test_file(1)) && !retro_unserialize(state.data(), size), "état d'un autre programme");
    retro_unload_game();

    // Le frontend peut reprendre un état avant la première image : sa sauvegarde l'emporte.
    check(load(test_file()) && retro_unserialize(state.data(), size) && save_file() == first, "état repris au lancement");
    // Un programme arrêté n'a plus d'état ; un état d'avant le ranime.
    held[RETRO_DEVICE_ID_JOYPAD_START] = held[RETRO_DEVICE_ID_JOYPAD_SELECT] = true;
    run(3);
    held = {};
    auto stopped = state;
    check(!retro_serialize(stopped.data(), size) && retro_unserialize(state.data(), size), "programme arrêté, puis ranimé");
    run(2);
    check(shown(count) == 1 && shown(buttons) == 0, "il répond de nouveau");
    retro_unload_game();
}

// Codes Action Replay 3DS du menu : appliqués à chaque image, gardés après un
// redémarrage ou un état ; un code refusé le dit et laisse sa place vide.
void cheats_test() {
    const auto top_pixel = [] { return frame.at(239 * 400); };
    // L'instruction qui montre le compte devient mov r0, #42.
    const auto& program = ravenemu::n3ds::testing::test_program;
    const auto place = std::ranges::find(program, 0xe1a0'0007U) - program.begin();
    constexpr std::string_view digits = "0123456789ABCDEF";
    const auto address = 0x10'0000U + 4U * static_cast<std::uint32_t>(place);
    std::string count_is_42;
    for (unsigned shift = 32; shift > 0; shift -= 4) count_is_42 += digits[address >> (shift - 4U) & 15U];
    count_is_42 += " E3A0002A";

    check(load(test_file()), "programme chargé");
    retro_cheat_set(0, true, "D3000000 10000000+0F000000 ABCDEF00");  // la mémoire vidéo, à 0x1f000000
    run(3);
    check(top_pixel() == 0xab'cdef && shown(count) == 1, "code appliqué");
    retro_cheat_set(2, true, count_is_42.c_str());
    run(2);
    check(shown(count) == 42, "instruction du programme remplacée");
    std::vector<std::uint8_t> state(retro_serialize_size());
    check(retro_serialize(state.data(), state.size()), "état pris");
    retro_reset();
    run(3);
    check(top_pixel() == 0xab'cdef && shown(count) == 42, "redémarrage : les codes restent");

    last_message.clear();
    retro_cheat_set(1, true, "C5000000 00010001");
    check(last_message.starts_with("Raven3DS : code de triche 2 refusé ("), "code refusé : message à l'écran");
    retro_cheat_set(0, true, "D3000000 10000000 DD000000 00000001 0F000000 00FF0000 D0000000 00000000 "
                             "DD000000 00000002 0F000000 0000FF00");
    held[RETRO_DEVICE_ID_JOYPAD_A] = true;
    run(2);
    check(top_pixel() == 0xff00, "bouton A tenu");
    held = {};
    held[RETRO_DEVICE_ID_JOYPAD_B] = true;
    run(2);
    held = {};
    check(top_pixel() == 0xff, "bouton B tenu");

    retro_cheat_reset();
    retro_reset();
    run(3);
    check(top_pixel() == 0x12'3456 && shown(count) == 3, "codes retirés");
    check(retro_unserialize(state.data(), state.size()), "état repris");
    run(2);
    check(shown(count) == 42, "un état garde ce que les codes ont écrit");
    retro_unload_game();
    retro_cheat_set(0, true, "00100000 00000001");
    retro_cheat_reset();
}

// La mémoire du jeu, que RetroAchievements et la recherche de codes du frontend
// lisent : toujours à la même adresse, même quand une autre console remplace la première.
void memory_test() {
    check(load(test_file()), "programme chargé");
    auto* ram = static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    const auto size = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    check(ram != nullptr && size == std::size_t{64} << 20U, "mémoire des applications");
    check(achievements_supported && memory_map.size() == 1 && memory_map[0].ptr == ram && memory_map[0].len == size &&
              memory_map[0].start == 0x2000'0000 && memory_map[0].flags == RETRO_MEMDESC_SYSTEM_RAM,
          "carte mémoire, à son adresse physique");
    const auto find = [&](std::uint32_t wanted) {
        for (std::size_t at = 0; at + 4 <= size; at += 4)
            if (std::memcmp(ram + at, &wanted, 4) == 0) return at;
        return size;
    };
    const auto color = find(0x1234'5600);  // dans le programme, avant qu'il le lise
    check(color != size, "le programme y est");
    const std::uint32_t other = 0x00be'ef00;
    std::memcpy(ram + color, &other, 4);
    run(3);
    check(frame.at(239 * 400) == 0xbeef, "ce que le frontend y écrit, le programme le lit");
    std::vector<std::uint8_t> state(retro_serialize_size());
    check(retro_serialize(state.data(), state.size()), "état pris");

    const auto same_place = [&] { return retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM) == ram; };
    ram[size - 1] = 0x5a;
    retro_reset();
    check(same_place() && find(0x1234'5600) == color && ram[size - 1] == 0, "redémarrage : même adresse, mémoire neuve");
    run(3);
    check(frame.at(239 * 400) == 0x12'3456, "le programme redémarré s'en sert");
    check(retro_unserialize(state.data(), state.size()) && same_place() && find(other) == color, "état : même adresse, sa mémoire");
    std::memcpy(ram + color, &state[0], 4);
    check(!retro_unserialize(state.data(), 100) && same_place() && std::memcmp(ram + color, &state[0], 4) == 0, "état refusé : rien ne bouge");
    retro_unload_game();
    check(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM) == nullptr && retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 0,
          "sans jeu, pas de mémoire");
}

void settings_test() {
    constexpr unsigned japan = 0, america = 1, europe = 2;
    constexpr unsigned english = 1, french = 2, italian = 4;
    const auto started = [](std::uint32_t regions) {
        check(load(test_file(regions)), "programme chargé");
        run(3);
        const auto value = shown(settings);
        retro_unload_game();
        return value;
    };
    check(started(0) == (french << 8U | europe), "sans réglage : français, Europe");
    check(started(1U << america) == (french << 8U | america), "jeu vendu en Amérique");
    check(started(0x7fff'ffff) == (french << 8U | europe), "jeu de toutes les régions");
    option_values = {{"ravenemu_n3ds_language", "it"}, {"ravenemu_n3ds_region", "japan"}};
    check(started(1U << america) == (italian << 8U | japan), "réglages du joueur");
    option_values = {{"ravenemu_n3ds_language", "en"}};
    check(started(0) == (english << 8U | europe), "anglais");
    option_values = {{"ravenemu_n3ds_processor", "interpreted"}};
    check(started(0) == (french << 8U | europe), "processeurs interprétés");
    option_values.clear();
}

void stop_test() {
    check(load(test_file()), "programme chargé");
    run(3);
    held[RETRO_DEVICE_ID_JOYPAD_START] = held[RETRO_DEVICE_ID_JOYPAD_SELECT] = true;
    last_message.clear();
    run(3);
    held = {};
    check(last_message.find("s'est arrêté") != std::string::npos, "faute du programme : dite à l'écran");
    audio_frames = loud_frames = 0;
    run(2);
    check(audio_frames == 2 * 547 && loud_frames == 0, "un programme arrêté se tait, au bon débit");
    last_message.clear();
    run(3);
    check(last_message.empty() && frame.at(239 * 400) == 0x12'3456 && shown(buttons) == 0xc, "une seule fois, la dernière image reste");
    retro_reset();
    run(3);
    check(shown(buttons) == 0 && shown(count) == 2, "redémarré");
    last_message.clear();
    held[RETRO_DEVICE_ID_JOYPAD_X] = held[RETRO_DEVICE_ID_JOYPAD_Y] = true;
    run(1);  // plus longtemps, il se relancerait encore
    held = {};
    run(3);
    check(shown(buttons) == 0 && shown(count) == 3 && last_message.empty(), "le programme s'est relancé, avec sa sauvegarde");
    held[RETRO_DEVICE_ID_JOYPAD_L] = held[RETRO_DEVICE_ID_JOYPAD_R] = true;
    run(3);
    held = {};
    check(last_message.find("terminé") != std::string::npos, "fin du programme : dite à l'écran");
    retro_unload_game();
}

} // namespace

int main() {
    try {
        std::filesystem::create_directories(directory);
        retro_set_environment(environment);
        retro_set_video_refresh(video);
        retro_set_audio_sample_batch(audio);
        retro_set_input_poll(input_poll);
        retro_set_input_state(input_state);
        retro_init();
        metadata_test();
        refused_test();
        picture_and_sound_test();
        controls_test();
        touch_and_layout_test();
        save_test();
        accessory_test();
        state_test();
        cheats_test();
        memory_test();
        settings_test();
        stop_test();
        retro_deinit();
        std::filesystem::remove(directory / "essai.3dsx");
        std::filesystem::remove(directory);
    } catch (const std::exception& error) {
        std::cerr << "Raven3DS : " << error.what() << '\n';
        return 1;
    }
    std::cout << "Raven3DS Libretro smoke test passed\n";
    return 0;
}
