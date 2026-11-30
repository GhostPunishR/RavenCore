// RavenNDS : le cœur Libretro du Nintendo DS. Un adaptateur à part de celui
// de RavenGBC et RavenGBA (libretro.cpp), sur la machine DS de RavenCore,
// démarrée directement, sans BIOS ni firmware de Nintendo.
// - Image : les deux écrans l'un sous l'autre, 256 × 384 en XRGB8888.
// - Son : stéréo à 32 728,5 Hz (1024 périodes système).
// - Manette : la croix, A, B, X, Y, L, R, Start et Select du DS ; deux
//   directions opposées ne s'appuient pas ensemble, comme sur la console.
// - Écran tactile : le pointeur du frontend (écran du téléphone ou souris)
//   sur l'écran du bas.
// - Horloge : la date et l'heure de l'appareil au chargement du jeu.
#include <libretro.h>

#include "machine/machine.hpp"

#ifndef RAVENEMU_VERSION
#error "RAVENEMU_VERSION comes from the CMake project version"
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <exception>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace nds = ravenemu::nds;

constexpr const char* name = "RavenNDS";
constexpr unsigned screen_width = 256, screen_height = 192;
constexpr unsigned width = screen_width, height = 2 * screen_height;
constexpr double fps = static_cast<double>(nds::system_clock_hz) / static_cast<double>(nds::LcdTiming::frame_cycles);
constexpr double sample_rate = static_cast<double>(nds::system_clock_hz) / 1024.0;
static_assert(nds::Hardware::screen_pixels == screen_width * screen_height);

// SAVE_RAM, la copie de la puce de sauvegarde que le frontend garde, a une
// taille fixe : celle de la plus grande puce que la détection choisit (Flash
// de 8 Mbit), car le type d'une puce ne se connaît qu'une fois le jeu lancé.
// La puce en occupe le début, le reste vaut 0xFF. Un fichier plus court, une
// sauvegarde brute de cartouche, remplit ce début : la puce le reprend quand
// la détection choisit son type (SaveMemory::set_backing).
constexpr std::size_t save_capacity = std::size_t{1} << 20U;
// Un état : "RVL1", sa longueur (32 bits, petit-boutiste), l'état de la
// machine, puis des zéros. Sa taille ne varie pas pendant le jeu : celle d'un
// état neuf, plus la puce de sauvegarde, plus une marge pour les parties de
// taille variable (polygones et sommets de la 3D, FIFO, environ 540 Kio au plus).
constexpr std::size_t state_header = 8;
constexpr std::size_t state_margin = std::size_t{1} << 20U;

retro_environment_t env_cb = nullptr;
retro_video_refresh_t video_cb = nullptr;
retro_audio_sample_t sample_cb = nullptr;
retro_audio_sample_batch_t batch_cb = nullptr;
retro_input_poll_t poll_cb = nullptr;
retro_input_state_t input_cb = nullptr;
retro_log_printf_t log_cb = nullptr;

struct Game {
    std::unique_ptr<nds::Machine> machine;
    std::vector<std::uint8_t> save_ram = std::vector<std::uint8_t>(save_capacity, 0xff);
    // Le frontend recopie le fichier de sauvegarde dans SAVE_RAM après le
    // chargement : la puce le reçoit avant la première image.
    bool pending_save_import = true;
    std::size_t state_capacity = 0;
    bool run_error_logged = false;
};
std::unique_ptr<Game> game;

void log_line(retro_log_level level, const std::string& text) {
    if (log_cb) log_cb(level, "[%s] %s\n", name, text.c_str());
}
// Pour les gestionnaires d'exception de l'ABI C : n'alloue rien.
void log_failure(retro_log_level level, const char* what, const char* why) noexcept {
    if (log_cb) log_cb(level, "[%s] %s : %s\n", name, what, why);
}
void show_message(const std::string& text) {
    if (!env_cb) return;
    retro_message message{text.c_str(), 300};
    env_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
}
void report_load_failure(const std::string& reason) {
    log_line(RETRO_LOG_ERROR, "jeu refusé : " + reason);
    show_message(std::string(name) + " : jeu refusé (" + reason + ")");
}

// Date et heure locales de l'appareil, ramenées aux années de l'horloge du DS.
nds::DateTime host_date_time() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    if (localtime_s(&local, &now) != 0) return {};
#else
    if (!localtime_r(&now, &local)) return {};
#endif
    nds::DateTime date;
    date.year = static_cast<unsigned>(std::clamp(local.tm_year + 1900, 2000, 2099));
    date.month = static_cast<unsigned>(local.tm_mon + 1);
    date.day = static_cast<unsigned>(local.tm_mday);
    date.hour = static_cast<unsigned>(local.tm_hour);
    date.minute = static_cast<unsigned>(local.tm_min);
    date.second = static_cast<unsigned>(std::min(local.tm_sec, 59));  // sans seconde intercalaire
    return date;
}

// Une machine neuve sur la ROM, la puce de sauvegarde adossée à SAVE_RAM,
// l'horloge à l'heure de l'appareil.
std::unique_ptr<nds::Machine> new_machine(std::span<const std::uint8_t> rom, const std::vector<std::uint8_t>& save_ram) {
    auto machine = std::make_unique<nds::Machine>(std::vector<std::uint8_t>(rom.begin(), rom.end()));
    machine->hw.card.save().set_backing(save_ram);
    machine->set_date_time(host_date_time());
    return machine;
}

// Une machine neuve sur la ROM d'une autre, dont elle reprend l'empreinte
// (sans elle, un état relu recalculerait le SHA-256 de toute la ROM).
std::unique_ptr<nds::Machine> machine_like(const nds::Machine& current, const std::vector<std::uint8_t>& save_ram) {
    auto machine = new_machine(current.hw.card.rom(), save_ram);
    machine->reuse_rom_hash(current);
    return machine;
}

// SAVE_RAM suit la puce : son contenu, au début, dès qu'il change.
void copy_chip_to_save_ram(nds::SaveMemory& chip) {
    const auto data = chip.data();
    std::copy_n(data.begin(), std::min(data.size(), game->save_ram.size()), game->save_ram.begin());
    chip.clear_dirty();
}
void update_save_ram() {
    auto& chip = game->machine->hw.card.save();
    if (chip.dirty()) copy_chip_to_save_ram(chip);
}
void import_save_ram_once() {
    if (!game->pending_save_import) return;
    game->pending_save_import = false;
    game->machine->hw.card.save().set_backing(game->save_ram);
}

struct Key { unsigned id; nds::Button button; };
constexpr std::array<Key, 12> keys{{
    {RETRO_DEVICE_ID_JOYPAD_UP, nds::Button::up},
    {RETRO_DEVICE_ID_JOYPAD_DOWN, nds::Button::down},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, nds::Button::left},
    {RETRO_DEVICE_ID_JOYPAD_RIGHT, nds::Button::right},
    {RETRO_DEVICE_ID_JOYPAD_A, nds::Button::a},
    {RETRO_DEVICE_ID_JOYPAD_B, nds::Button::b},
    {RETRO_DEVICE_ID_JOYPAD_X, nds::Button::x},
    {RETRO_DEVICE_ID_JOYPAD_Y, nds::Button::y},
    {RETRO_DEVICE_ID_JOYPAD_START, nds::Button::start},
    {RETRO_DEVICE_ID_JOYPAD_SELECT, nds::Button::select},
    {RETRO_DEVICE_ID_JOYPAD_L, nds::Button::l},
    {RETRO_DEVICE_ID_JOYPAD_R, nds::Button::r},
}};

// Coordonnée du pointeur (-0x7FFF à 0x7FFF sur l'image) en point de l'image,
// de 0 à size - 1 : 0x10000 pas répartis également entre les points.
constexpr unsigned pointer_axis(int value, unsigned size) {
    const auto shifted = static_cast<std::uint64_t>(std::clamp(value, -0x7fff, 0x7fff) + 0x8000);
    return static_cast<unsigned>((shifted * size) >> 16U);
}
static_assert(pointer_axis(-0x7fff, width) == 0 && pointer_axis(0x7fff, width) == width - 1);
static_assert(pointer_axis(-0x8000, height) == 0 && pointer_axis(0x8000, height) == height - 1);
static_assert(pointer_axis(-1, height) == screen_height - 1 && pointer_axis(0, height) == screen_height,
              "le milieu de l'image : première ligne de l'écran du bas");

// Crayon posé là où le pointeur appuie, s'il est sur l'écran du bas.
void read_touch(nds::Machine& machine) {
    if (input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) == 0) {
        machine.set_touch(false);
        return;
    }
    const auto x = pointer_axis(input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X), width);
    const auto y = pointer_axis(input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y), height);
    if (y < screen_height) machine.set_touch(false);
    else machine.set_touch(true, x, y - screen_height);
}
void read_input(nds::Machine& machine) {
    if (!input_cb) return;
    std::array<bool, keys.size()> held{};
    for (std::size_t index = 0; index < keys.size(); ++index)
        held[index] = input_cb(0, RETRO_DEVICE_JOYPAD, 0, keys[index].id) != 0;
    // keys commence par haut, bas, gauche, droite.
    if (held[0] && held[1]) held[0] = held[1] = false;
    if (held[2] && held[3]) held[2] = held[3] = false;
    for (std::size_t index = 0; index < keys.size(); ++index) machine.set_button(keys[index].button, held[index]);
    read_touch(machine);
}
void set_input_descriptors() {
    static const std::array<retro_input_descriptor, 16> descriptors{{
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "D-Pad Left"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "D-Pad Up"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "D-Pad Down"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "Y"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "X"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Select"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "L"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "R"},
        {0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X, "Touch X"},
        {0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y, "Touch Y"},
        {0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED, "Touch"},
        {0, 0, 0, 0, nullptr},
    }};
    env_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, const_cast<retro_input_descriptor*>(descriptors.data()));
}

// Le son produit pendant l'image, retiré de la machine même quand le frontend
// n'en veut pas (avance rapide, run-ahead), sans quoi il s'accumulerait.
void refresh_audio(bool deliver) {
    auto& samples = game->machine->audio();
    const auto frames = samples.size() / 2;
    if (deliver && batch_cb) {
        for (std::size_t done = 0; done < frames;) {
            const auto taken = batch_cb(samples.data() + 2 * done, frames - done);
            if (taken == 0) break;
            done += std::min(taken, frames - done);
        }
    } else if (deliver && sample_cb) {
        for (std::size_t index = 0; index < frames; ++index) sample_cb(samples[2 * index], samples[2 * index + 1]);
    }
    samples.clear();
}
int wanted_av() {
    int flags = 0;
    if (env_cb && env_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &flags)) return flags;
    return RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
}

std::uint32_t read_le32(const std::uint8_t* bytes) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < 4; ++index) value |= std::uint32_t{bytes[index]} << (8U * index);
    return value;
}

} // namespace

extern "C" {

void retro_set_environment(retro_environment_t callback) {
    env_cb = callback;
    if (!env_cb) return;
    retro_log_callback logging{};
    log_cb = env_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging) ? logging.log : nullptr;
}
void retro_set_video_refresh(retro_video_refresh_t callback) { video_cb = callback; }
void retro_set_audio_sample(retro_audio_sample_t callback) { sample_cb = callback; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) { batch_cb = callback; }
void retro_set_input_poll(retro_input_poll_t callback) { poll_cb = callback; }
void retro_set_input_state(retro_input_state_t callback) { input_cb = callback; }
void retro_set_controller_port_device(unsigned, unsigned) {}
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_init(void) {}
void retro_deinit(void) { game.reset(); }

void retro_get_system_info(struct retro_system_info* info) {
    if (!info) return;
    info->library_name = name;
    info->library_version = RAVENEMU_VERSION;
    info->valid_extensions = "nds";
    info->need_fullpath = false;
    info->block_extract = false;
}
void retro_get_system_av_info(struct retro_system_av_info* info) {
    if (!info) return;
    info->geometry.base_width = width;
    info->geometry.base_height = height;
    info->geometry.max_width = width;
    info->geometry.max_height = height;
    info->geometry.aspect_ratio = static_cast<float>(width) / static_cast<float>(height);
    info->timing.fps = fps;
    info->timing.sample_rate = sample_rate;
}

bool retro_load_game(const struct retro_game_info* info) {
    game.reset();
    if (!env_cb) return false;
    if (!info || !info->data || !info->size) {
        report_load_failure("aucune donnée de jeu reçue");
        return false;
    }
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        report_load_failure("le frontend refuse les pixels XRGB8888");
        return false;
    }
    try {
        auto loaded = std::make_unique<Game>();
        const std::span rom{static_cast<const std::uint8_t*>(info->data), info->size};
        loaded->machine = new_machine(rom, loaded->save_ram);
        const auto state_bytes = loaded->machine->save_state().size();
        if (state_bytes > std::numeric_limits<std::uint32_t>::max() - save_capacity - state_margin - state_header)
            throw std::runtime_error("état instantané trop grand");
        loaded->state_capacity = state_header + state_bytes + save_capacity + state_margin;
        game = std::move(loaded);
        set_input_descriptors();
        return true;
    } catch (const std::exception& error) {
        game.reset();
        try {
            report_load_failure(error.what());
        } catch (const std::exception&) {
            log_failure(RETRO_LOG_ERROR, "jeu refusé", error.what());
        }
        return false;
    }
}
bool retro_load_game_special(unsigned, const struct retro_game_info*, std::size_t) { return false; }
void retro_unload_game(void) { game.reset(); }

// Une machine neuve, comme à l'allumage ; la puce garde ce que le jeu y a écrit.
void retro_reset(void) {
    if (!game) return;
    try {
        import_save_ram_once();
        game->machine = machine_like(*game->machine, game->save_ram);
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "redémarrage refusé", error.what());
    }
}
void retro_run(void) {
    if (!game) return;
    try {
        import_save_ram_once();
        if (poll_cb) poll_cb();
        auto& machine = *game->machine;
        read_input(machine);
        machine.run_frame();
        update_save_ram();
        const int av = wanted_av();
        if (video_cb) video_cb(machine.frame().data(), width, height, width * sizeof(std::uint32_t));
        refresh_audio((av & RETRO_AV_ENABLE_AUDIO) != 0);
    } catch (const std::exception& error) {
        // Jamais d'exception à travers l'ABI C ; signalée une fois par jeu.
        if (!game->run_error_logged) log_failure(RETRO_LOG_ERROR, "image interrompue", error.what());
        game->run_error_logged = true;
    }
}

std::size_t retro_serialize_size(void) { return game ? game->state_capacity : 0; }
bool retro_serialize(void* data, std::size_t size) {
    if (!game || !data || size < game->state_capacity) return false;
    try {
        import_save_ram_once();
        const auto state = game->machine->save_state();
        if (state.size() > game->state_capacity - state_header) {
            log_line(RETRO_LOG_WARN, "état instantané plus grand que prévu");
            return false;
        }
        auto* bytes = static_cast<std::uint8_t*>(data);
        std::memset(bytes, 0, game->state_capacity);
        std::memcpy(bytes, "RVL1", 4);
        const auto length = static_cast<std::uint32_t>(state.size());
        for (unsigned index = 0; index < 4; ++index) bytes[4 + index] = static_cast<std::uint8_t>(length >> (8U * index));
        std::memcpy(bytes + state_header, state.data(), state.size());
        return true;
    } catch (const std::exception&) {
        return false;
    }
}
// L'état est lu dans une machine neuve, qui ne remplace l'ancienne qu'une
// fois l'état accepté. La puce de l'état devient la sauvegarde.
bool retro_unserialize(const void* data, std::size_t size) {
    if (!game || !data || size < state_header) return false;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    if (std::memcmp(bytes, "RVL1", 4) != 0) return false;
    const auto length = read_le32(bytes + 4);
    if (length > size - state_header) return false;
    try {
        import_save_ram_once();
        auto machine = machine_like(*game->machine, game->save_ram);
        machine->load_state({bytes + state_header, length});
        game->machine = std::move(machine);
        copy_chip_to_save_ram(game->machine->hw.card.save());
        return true;
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_WARN, "état refusé", error.what());
        return false;
    }
}
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned, bool, const char*) {}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

// Seule la puce de sauvegarde est exposée, en écriture : SAVE_RAM.
void* retro_get_memory_data(unsigned id) {
    return game && id == RETRO_MEMORY_SAVE_RAM ? game->save_ram.data() : nullptr;
}
std::size_t retro_get_memory_size(unsigned id) {
    return game && id == RETRO_MEMORY_SAVE_RAM ? game->save_ram.size() : 0;
}

} // extern "C"
