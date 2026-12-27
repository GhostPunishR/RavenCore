// RavenN64 : le cœur Libretro de la Nintendo 64, encore à l'essai, sur la
// machine de RavenCore, démarrée sans la ROM de la PIF.
// - Image : celle que le jeu règle, jusqu'à 640 × 576 en XRGB8888, montrée en 4/3.
// - Son : stéréo à 48 000 Hz, quelle que soit la cadence du jeu.
// - Manettes : quatre, avec leur accessoire (n64/input.hpp, n64/options.hpp).
// - Sauvegardes : SAVE_RAM contient, dans l'ordre, l'EEPROM (2 Kio), les quatre
//   Controller Paks (32 Kio chacun), la SRAM ou la FlashRAM (128 Kio), puis
//   l'horloge de la cartouche (32 octets), qui suit celle de l'appareil.
// - Transfer Paks : des cartouches Game Boy chargées avec le jeu, une par manette
//   (n64/game_paks.hpp).
// - Disques 64DD : seuls, ou avec une cartouche (n64/disk.hpp).
// - Micro : l'appareil à commande vocale, à la place de la manette 4
//   (n64/voice.hpp).
// - Codes de triche : les codes GameShark (cheats/gameshark.hpp), une fois par
//   trame ; le bouton de l'appareil est L3.
// - RetroAchievements : la mémoire centrale (n64/achievements.hpp).
#include "common/frontend.hpp"
#include "common/local_time.hpp"
#include "common/state_container.hpp"

#include <libretro.h>

#include "cheats/gameshark.hpp"
#include "machine/machine.hpp"
#include "n64/achievements.hpp"
#include "n64/disk.hpp"
#include "n64/game_paks.hpp"
#include "n64/input.hpp"
#include "n64/options.hpp"
#include "n64/voice.hpp"

#ifndef RAVENEMU_VERSION
#error "RAVENEMU_VERSION comes from the CMake project version"
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace ravenemu::libretro;

namespace {

namespace n64 = ravenemu::n64;

constexpr const char* name = "RavenN64";
constexpr const char* cartridge_extensions = "z64|n64|v64";
constexpr const char* extensions = "z64|n64|v64|ndd";
constexpr unsigned first_transfer_subsystem = 1;
constexpr unsigned disk_subsystem = first_transfer_subsystem + N64GamePaks::count;
// Un état (common/state_container.hpp) a une taille fixe pendant le jeu : celle
// d'une console neuve, plus ce qu'elle peut y ajouter.
constexpr std::size_t state_header = 8;

struct Game {
    std::shared_ptr<const n64::Rom> rom;
    // Lue et écrite par le frontend, à la même adresse jusqu'au déchargement.
    std::shared_ptr<n64::SaveData> save = std::make_shared<n64::SaveData>();
    n64::SaveType save_type = n64::SaveType::automatic;
    bool expansion_pak = true;
    std::unique_ptr<n64::Machine> machine;
    bool started = false; // la console a tourné depuis son allumage
    N64GamePaks game_paks;
    N64Disk disk;
    N64Voice voice;
    n64::GameShark cheats;
    N64AchievementMemory achievement_memory;
    std::size_t state_capacity = 0;
    std::size_t width = 320, height = 240;
    bool run_error_logged = false;
};
std::unique_ptr<Game> game;
// Le frontend peut brancher les manettes avant de charger le jeu.
N64Controllers controllers;

void plug_accessories(n64::Machine& machine, Game& owner) {
    for (std::size_t port = 0; port < N64Controllers::count; ++port)
        machine.insert_accessory(port, n64_options::accessory(port, owner.game_paks.game(port) != nullptr));
    owner.voice.plug(machine);
}

void set_time(n64::Machine& machine) {
    const std::tm now = local_time();
    const auto seconds = n64::to_seconds({.year = now.tm_year + 1900, .month = now.tm_mon + 1, .day = now.tm_mday, .hour = now.tm_hour,
                                          .minute = now.tm_min, .second = now.tm_sec});
    machine.set_time(seconds.value_or(0));
}

// Une console à l'allumage, avec les réglages pris au chargement du jeu.
std::unique_ptr<n64::Machine> new_machine(Game& owner) {
    auto machine = std::make_unique<n64::Machine>(
        owner.rom, n64::MachineOptions{.expansion_pak = owner.expansion_pak, .save_type = owner.save_type, .save = owner.save,
                                       .disk = owner.disk.disk(), .disk_firmware = owner.disk.firmware()});
    set_time(*machine);
    for (std::size_t port = 0; port < N64GamePaks::count; ++port) machine->insert_game_pak(port, owner.game_paks.game(port));
    plug_accessories(*machine, owner);
    return machine;
}

// Les fichiers du joueur, que le frontend a mis en mémoire après le chargement.
void import_saves_once() {
    game->game_paks.import_saves_once();
    game->disk.import_saves_once();
}

// Certains codes changent le programme du jeu avant sa première instruction : au
// chargement, puis à chaque redémarrage.
void start_console() {
    if (std::exchange(game->started, true) || !game->cheats.patches_boot()) return;
    if (game->machine->run_to_entry_point()) game->cheats.patch_boot(game->machine->rdram());
    else log_line(RETRO_LOG_WARN, "codes de démarrage non appliqués : le jeu n'a pas démarré");
}

retro_game_geometry geometry(std::size_t width, std::size_t height) {
    retro_game_geometry shape{};
    shape.base_width = static_cast<unsigned>(width);
    shape.base_height = static_cast<unsigned>(height);
    shape.max_width = n64::VideoFrame::maximum_width;
    shape.max_height = n64::VideoFrame::maximum_height;
    shape.aspect_ratio = 4.0F / 3.0F; // un téléviseur étire toute image à sa taille
    return shape;
}

bool is_pal() { return game && game->rom->header().tv == n64::TvType::pal; }

void show_frame() {
    if (!video_cb) return;
    const auto& frame = game->machine->frame();
    // Tant que le jeu n'a rien réglé, l'image est vide : un écran noir.
    static const std::vector<std::uint32_t> black(320 * 240);
    const bool empty = frame.pixels.empty();
    const std::size_t width = empty ? 320 : frame.width;
    const std::size_t height = empty ? 240 : frame.height;
    if (width != game->width || height != game->height) {
        game->width = width;
        game->height = height;
        auto shape = geometry(width, height);
        env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &shape);
    }
    video_cb(empty ? black.data() : frame.pixels.data(), static_cast<unsigned>(width), static_cast<unsigned>(height), width * sizeof(std::uint32_t));
}

// Le jeu et une à quatre cartouches Game Boy, ou un disque 64DD, au menu
// « Charger un contenu » du frontend, qui les demande tous : un sous-système par
// nombre de cartouches.
void declare_subsystems() {
    static const std::array<retro_subsystem_memory_info, N64GamePaks::count + 1> saves{{
        {"srm", RETRO_MEMORY_SAVE_RAM},
        {"srm", N64GamePaks::first_save_ram}, {"srm", N64GamePaks::first_save_ram + 1},
        {"srm", N64GamePaks::first_save_ram + 2}, {"srm", N64GamePaks::first_save_ram + 3},
    }};
    static const std::array<retro_subsystem_rom_info, N64GamePaks::count + 1> roms{{
        {"Jeu Nintendo 64", cartridge_extensions, false, false, true, &saves[0], 1},
        {"Jeu Game Boy de la manette 1", "gb|gbc", false, false, true, &saves[1], 1},
        {"Jeu Game Boy de la manette 2", "gb|gbc", false, false, true, &saves[2], 1},
        {"Jeu Game Boy de la manette 3", "gb|gbc", false, false, true, &saves[3], 1},
        {"Jeu Game Boy de la manette 4", "gb|gbc", false, false, true, &saves[4], 1},
    }};
    static const retro_subsystem_memory_info written{"ram", N64Disk::save_ram};
    static const std::array<retro_subsystem_rom_info, 2> disk_roms{{
        {"Jeu Nintendo 64", cartridge_extensions, false, false, true, &saves[0], 1},
        {"Disque 64DD", N64Disk::extensions, false, false, true, &written, 1},
    }};
    static const std::array<retro_subsystem_info, N64GamePaks::count + 2> subsystems{{
        {"Transfer Pak : 1 jeu Game Boy", "transfer1", roms.data(), 2, first_transfer_subsystem},
        {"Transfer Pak : 2 jeux Game Boy", "transfer2", roms.data(), 3, first_transfer_subsystem + 1},
        {"Transfer Pak : 3 jeux Game Boy", "transfer3", roms.data(), 4, first_transfer_subsystem + 2},
        {"Transfer Pak : 4 jeux Game Boy", "transfer4", roms.data(), 5, first_transfer_subsystem + 3},
        {"64DD : un jeu et un disque", "n64dd", disk_roms.data(), 2, disk_subsystem},
        {},
    }};
    env_cb(RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO, const_cast<retro_subsystem_info*>(subsystems.data()));
}

void restore_game_paks(const N64GamePaks::Snapshot& before) {
    try {
        game->game_paks.restore(before);
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "cartouches Game Boy non rétablies", error.what());
    }
}

} // namespace

const char* ravenemu::libretro::core_name() noexcept { return name; }

extern "C" {

void retro_set_environment(retro_environment_t callback) {
    env_cb = callback;
    if (!env_cb) return;
    retro_log_callback logging{};
    log_cb = env_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging) ? logging.log : nullptr;
    // La carte mémoire vient avec le jeu (n64/achievements.hpp).
    bool achievements = true;
    env_cb(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &achievements);
    n64_options::declare();
    declare_subsystems();
}
void retro_set_video_refresh(retro_video_refresh_t callback) { video_cb = callback; }
void retro_set_audio_sample(retro_audio_sample_t callback) { sample_cb = callback; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) { batch_cb = callback; }
void retro_set_input_poll(retro_input_poll_t callback) { poll_cb = callback; }
void retro_set_input_state(retro_input_state_t callback) { input_cb = callback; }
void retro_set_controller_port_device(unsigned port, unsigned device) { controllers.connect(port, device != RETRO_DEVICE_NONE); }
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_init(void) { controllers = {}; }
void retro_deinit(void) { game.reset(); }

void retro_get_system_info(struct retro_system_info* info) {
    if (!info) return;
    info->library_name = name;
    info->library_version = RAVENEMU_VERSION;
    info->valid_extensions = extensions;
    info->need_fullpath = false;
    info->block_extract = false;
}
void retro_get_system_av_info(struct retro_system_av_info* info) {
    if (!info) return;
    info->geometry = game ? geometry(game->width, game->height) : geometry(320, 240);
    info->timing.fps = game ? game->machine->field_rate() : 60.0;
    info->timing.sample_rate = n64::Machine::sample_rate;
}

}

namespace {

std::span<const std::uint8_t> bytes_of(const retro_game_info& info) { return {static_cast<const std::uint8_t*>(info.data), info.size}; }

// Un fichier seul est une cartouche ou un disque.
void insert_games(Game& loaded, const retro_game_info& info, std::span<const retro_game_info> game_boy_games, const retro_game_info* disk) {
    const auto image = bytes_of(info);
    if (!disk && N64Disk::is_image(image)) {
        loaded.rom = n64::Rom::none();
        loaded.disk.load(image, loaded.save);
        return;
    }
    loaded.rom = std::make_shared<const n64::Rom>(std::vector<std::uint8_t>(image.begin(), image.end()));
    loaded.game_paks.load(game_boy_games);
    if (disk) loaded.disk.load(bytes_of(*disk), nullptr);
}

// Le jeu, et les cartouches Game Boy de ses Transfer Paks ou le disque qui
// l'accompagnent.
bool load(const retro_game_info* info, std::span<const retro_game_info> game_boy_games, const retro_game_info* disk) {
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
        insert_games(*loaded, *info, game_boy_games, disk);
        loaded->save_type = n64_options::save_type();
        loaded->expansion_pak = n64_options::expansion_pak();
        loaded->machine = new_machine(*loaded);
        loaded->state_capacity = state_header + loaded->machine->save_state().size() + n64::Machine::state_growth;
        game = std::move(loaded);
        controllers.announce(N64Voice::wanted(*game->rom));
        game->achievement_memory.declare(game->machine->rdram().bytes());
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
} // namespace

extern "C" {

bool retro_load_game(const struct retro_game_info* info) { return load(info, {}, nullptr); }
bool retro_load_game_special(unsigned type, const struct retro_game_info* games, std::size_t count) {
    if (games && type >= first_transfer_subsystem && type < first_transfer_subsystem + N64GamePaks::count && count == type - first_transfer_subsystem + 2)
        return load(games, {games + 1, count - 1}, nullptr);
    if (games && type == disk_subsystem && count == 2) return load(games, {}, games + 1);
    game.reset();
    report_load_failure("sous-système inconnu");
    return false;
}
void retro_unload_game(void) {
    controllers.stop_rumble();
    game.reset();
}

void retro_reset(void) {
    if (!game) return;
    try {
        game->machine = new_machine(*game);
        game->started = false;
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "redémarrage refusé", error.what());
    }
}
void retro_run(void) {
    if (!game) return;
    try {
        if (poll_cb) poll_cb();
        auto& machine = *game->machine;
        if (n64_options::updated()) plug_accessories(machine, *game);
        import_saves_once();
        game->voice.update(machine);
        controllers.read(machine, game->voice.choosing());
        start_console();
        machine.run_field();
        game->cheats.run(machine.rdram(), controllers.gameshark_button());
        game->achievement_memory.refresh(machine.rdram().bytes());
        game->game_paks.update_saves();
        game->disk.update_saves();
        controllers.rumble(machine);
        show_frame();
        // Le son sort de la console même quand le frontend n'en veut pas.
        const auto samples = machine.take_samples();
        if ((wanted_av() & RETRO_AV_ENABLE_AUDIO) != 0) send_audio(samples);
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
        import_saves_once();
        StatePacker packer{static_cast<std::uint8_t*>(data), game->state_capacity, 1};
        if (packer.add(game->machine->save_state())) return true;
        log_line(RETRO_LOG_WARN, "état instantané plus grand que prévu");
        return false;
    } catch (const std::exception&) {
        return false;
    }
}
// L'état est lu dans une console neuve, qui ne remplace l'ancienne qu'une fois
// l'état accepté. Ses sauvegardes deviennent celles du jeu ; s'il est refusé,
// elles redeviennent ce qu'elles étaient.
bool retro_unserialize(const void* data, std::size_t size) {
    if (!game || !data) return false;
    std::unique_ptr<const n64::SaveData> before;
    N64GamePaks::Snapshot game_paks_before;
    try {
        import_saves_once();
        game_paks_before = game->game_paks.snapshot();
        const auto states = unpack_states(static_cast<const std::uint8_t*>(data), size, 1);
        if (!states) return false;
        auto machine = new_machine(*game);
        before = std::make_unique<const n64::SaveData>(*game->save);
        machine->load_state(states->front());
        set_time(*machine);
        plug_accessories(*machine, *game);
        game->machine = std::move(machine);
        game->started = true;
        return true;
    } catch (const std::exception& error) {
        if (before) {
            *game->save = *before;
            restore_game_paks(game_paks_before);
        }
        log_failure(RETRO_LOG_WARN, "état refusé", error.what());
        return false;
    }
}
void retro_cheat_reset(void) {
    if (game) game->cheats.clear();
}
// Une entrée du menu : un code GameShark, ses lignes séparées par '+', des
// espaces ou des retours à la ligne. Un code refusé dit pourquoi, à l'écran et
// dans le journal ; sa place reste vide.
void retro_cheat_set(unsigned index, bool enabled, const char* code) {
    if (!game) return;
    try {
        game->cheats.set(index, enabled && code && *code, code ? code : "");
    } catch (const n64::GameSharkError& error) {
        try {
            const auto number = std::to_string(index + 1);
            log_line(RETRO_LOG_WARN, "code de triche " + number + " refusé : " + error.what());
            show_message(std::string{name} + " : code de triche " + number + " refusé (" + error.what() + ")");
        } catch (const std::exception&) {
        }
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "codes de triche non appliqués", error.what());
    }
}
unsigned retro_get_region(void) { return is_pal() ? RETRO_REGION_PAL : RETRO_REGION_NTSC; }

void* retro_get_memory_data(unsigned id) {
    if (!game) return nullptr;
    if (const auto written = game->disk.memory(id); !written.empty()) return written.data();
    if (id == RETRO_MEMORY_SAVE_RAM) return game->save->bytes().data();
    auto* save = game->game_paks.save_ram(id);
    return save && !save->empty() ? save->data() : nullptr;
}
std::size_t retro_get_memory_size(unsigned id) {
    if (!game) return 0;
    if (const auto written = game->disk.memory(id); !written.empty()) return written.size();
    if (id == RETRO_MEMORY_SAVE_RAM) return n64::SaveData::size;
    const auto* save = game->game_paks.save_ram(id);
    return save ? save->size() : 0;
}

} // extern "C"
