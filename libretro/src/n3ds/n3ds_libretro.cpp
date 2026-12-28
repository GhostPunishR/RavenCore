// Raven3DS : le cœur Libretro du Nintendo 3DS, à l'essai, sur la console de
// RavenCore, sans fichier système ni clé de Nintendo : un jeu chiffré est refusé.
// - Image : les deux écrans l'un sous l'autre, 400 × 480 en XRGB8888, sans relief.
// - Son : celui du processeur sonore, à 32 728,5 Hz ; du silence quand le programme s'arrête.
// - Manette : la croix, le stick, A, B, X, Y, L, R, Start et Select.
// - Écran tactile : le pointeur du frontend sur l'écran du bas.
// - Sauvegarde : SAVE_RAM (save_memory.hpp). La carte SD se vide à la fermeture.
// - États instantanés : la console entière, sauvegarde et carte SD comprises. À la
//   lecture, l'horloge du jeu reprend l'heure de l'appareil.
// - Codes de triche : Action Replay 3DS (cheats/action_replay.hpp).
// - Mémoire du jeu, à adresse fixe jusqu'à sa fermeture : SYSTEM_RAM, et la carte
//   mémoire que lirait RetroAchievements, qui n'a pas encore ouvert la 3DS.
#include "common/frontend.hpp"
#include "common/local_time.hpp"
#include "common/state_container.hpp"

#include <libretro.h>

#include "cheats/action_replay.hpp"
#include "machine/console.hpp"
#include "n3ds/game_file.hpp"
#include "n3ds/input.hpp"
#include "n3ds/options.hpp"
#include "n3ds/save_memory.hpp"
#include "n3ds/screens.hpp"

#ifndef RAVENEMU_VERSION
#error "RAVENEMU_VERSION comes from the CMake project version"
#endif

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace ravenemu::libretro;

namespace {

namespace n3ds = ravenemu::n3ds;

constexpr const char* name = "Raven3DS";
constexpr std::uint32_t cycles_per_sample = n3ds::SoundProcessor::cycles_per_sample;
constexpr double fps = static_cast<double>(n3ds::clock_frequency) / static_cast<double>(n3ds::Console::cycles_per_frame);
constexpr double sample_rate = static_cast<double>(n3ds::clock_frequency) / static_cast<double>(cycles_per_sample);

struct Game {
    n3ds::Program program;  // pour redémarrer
    std::shared_ptr<n3ds::Storage> storage = std::make_shared<n3ds::Storage>();
    std::unique_ptr<n3ds::Console> console;
    SaveMemory save;
    n3ds::ActionReplay cheats;  // ceux du frontend : un redémarrage ou un état n'y change rien
    // Le frontend remplit SAVE_RAM après le chargement : la console la reçoit
    // avant la première image.
    bool pending_save_import = true;
    bool save_too_large = false;
    bool stopped = false;  // le programme a fini, ou commis une faute
    Screens screens;
};
std::unique_ptr<Game> game;

// Date et heure de l'appareil dans son fuseau, en secondes depuis 1970.
std::int64_t host_time() {
    const std::tm local = local_time();
    const auto day = std::chrono::sys_days{std::chrono::year{local.tm_year + 1900} /
                                           std::chrono::month{static_cast<unsigned>(local.tm_mon + 1)} /
                                           std::chrono::day{static_cast<unsigned>(local.tm_mday)}};
    return std::chrono::seconds{day.time_since_epoch()}.count() + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

std::unique_ptr<n3ds::Console> new_console(const Game& target, std::shared_ptr<n3ds::Storage> storage,
                                          std::optional<n3ds::ApplicationJump> arrival = {}) {
    n3ds::Settings settings;
    settings.language = n3ds_options::language();
    settings.region = n3ds_options::region(target.program);
    settings.local_time = host_time();
    settings.storage = std::move(storage);
    settings.recompile = n3ds_options::recompile();
    settings.circle_pad_pro = n3ds_options::circle_pad_pro();
    settings.arrival = std::move(arrival);
    settings.log = [](std::string_view text) { log_line(RETRO_LOG_INFO, std::string{text}); };
    return std::make_unique<n3ds::Console>(target.program, settings);
}
// La console neuve garde la mémoire de l'ancienne, que le frontend connaît par son
// adresse.
void replace_console(std::unique_ptr<n3ds::Console> console) {
    console->take_memory_of(*game->console);
    game->console = std::move(console);
    game->stopped = false;
}

// La mémoire des applications, à son adresse physique. RetroAchievements n'a pas
// encore de carte mémoire de la 3DS ; il faudra suivre la sienne.
void declare_memory_map(n3ds::Console& console) {
    const auto memory = console.application_memory();
    retro_memory_descriptor descriptor{};
    descriptor.flags = RETRO_MEMDESC_SYSTEM_RAM;
    descriptor.ptr = memory.data();
    descriptor.start = n3ds::fcram_begin;
    descriptor.len = memory.size();
    retro_memory_map map{&descriptor, 1};
    env_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
}
// Ce que le frontend lit et écrit, à adresse fixe jusqu'au déchargement du jeu.
std::span<std::uint8_t> memory(unsigned id) {
    if (!game) return {};
    if (id == RETRO_MEMORY_SAVE_RAM) return game->save.bytes();
    if (id == RETRO_MEMORY_SYSTEM_RAM) return game->console->application_memory();
    return {};
}

// Libretro veut une taille fixe : la mémoire du jeu, et de quoi garder à côté les
// autres mémoires, celle du système, les sauvegardes et la carte SD.
std::size_t state_capacity() {
    constexpr std::size_t others = std::size_t{40} << 20U;
    return game->program.application_memory + others;
}

void import_save_once() {
    if (!game->pending_save_import) return;
    game->pending_save_import = false;
    if (!game->save.restore(*game->storage)) {
        log_line(RETRO_LOG_ERROR, "sauvegarde illisible");
        show_message(std::string{name} + " : sauvegarde illisible, le jeu commence sans elle");
    }
}
void export_save() {
    const auto fits = game->save.update(*game->storage);
    if (!fits && !game->save_too_large) {
        log_line(RETRO_LOG_ERROR, "sauvegarde trop grande");
        show_message(std::string{name} + " : sauvegarde trop grande, elle n'est plus gardée");
    }
    game->save_too_large = !fits;
}

retro_game_geometry geometry(const Screens& screens) {
    retro_game_geometry shape{};
    shape.base_width = screens.width();
    shape.base_height = screens.height();
    shape.max_width = Screens::max_width;
    shape.max_height = Screens::max_height;
    shape.aspect_ratio = static_cast<float>(screens.width()) / static_cast<float>(screens.height());
    return shape;
}
void update_layout() {
    if (!n3ds_options::updated()) return;
    const auto layout = n3ds_options::screen_layout();
    if (layout == game->screens.layout()) return;
    game->screens.set_layout(layout);
    auto shape = geometry(game->screens);
    env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &shape);
}

// Le programme s'arrête : sa dernière image reste à l'écran.
void stop(const std::string& message) {
    game->stopped = true;
    log_line(RETRO_LOG_WARN, message);
    show_message(std::string{name} + " : " + message);
}
void run_console() {
    if (game->stopped) return;
    try {
        const auto controls = n3ds_input::read(game->screens);
        game->cheats.run(*game->console, controls);
        game->console->run_frame(controls);
        if (!game->console->finished()) return;
        if (auto jump = game->console->relaunch()) return replace_console(new_console(*game, game->storage, std::move(jump)));
        stop("le programme est terminé");
    } catch (const std::exception& error) {
        stop(std::string{"le programme s'est arrêté : "} + error.what());
    }
}

void send_picture() {
    if (!video_cb) return;
    const auto image = game->screens.compose(game->console->picture(n3ds::Screen::top), game->console->picture(n3ds::Screen::bottom));
    video_cb(image.pixels, image.width, image.height, image.width * sizeof(std::uint32_t));
}
void send_sound() {
    constexpr auto usual_count = static_cast<std::size_t>(n3ds::Console::cycles_per_frame / cycles_per_sample);
    const auto& sound = game->console->sound();
    std::vector<std::int16_t> samples;
    samples.reserve((usual_count + 1) * 2);
    if (!game->stopped)
        for (const auto& [left, right] : sound) samples.insert(samples.end(), {left, right});
    // Un programme arrêté se tait, sans priver le frontend de son débit.
    if (samples.empty()) samples.resize(usual_count * 2);
    send_audio(samples);
}

} // namespace

const char* ravenemu::libretro::core_name() noexcept { return name; }

extern "C" {

void retro_set_environment(retro_environment_t callback) {
    env_cb = callback;
    if (!env_cb) return;
    retro_log_callback logging{};
    log_cb = env_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging) ? logging.log : nullptr;
    bool achievements = true;
    env_cb(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &achievements);
    n3ds_options::declare();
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
    info->valid_extensions = "3dsx|3ds|cci|cxi";
    info->need_fullpath = true;  // un jeu pèse jusqu'à 4 Gio : lu au fur et à mesure
    info->block_extract = false;
}
void retro_get_system_av_info(struct retro_system_av_info* info) {
    if (!info) return;
    info->geometry = geometry(game ? game->screens : Screens{});
    info->timing.fps = fps;
    info->timing.sample_rate = sample_rate;
}

bool retro_load_game(const struct retro_game_info* info) {
    game.reset();
    if (!env_cb) return false;
    if (!info || !info->path || !*info->path) {
        report_load_failure("aucun fichier de jeu reçu");
        return false;
    }
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        report_load_failure("le frontend refuse les pixels XRGB8888");
        return false;
    }
    try {
        auto loaded = std::make_unique<Game>();
        loaded->program = n3ds::read_program(open_game_file(info->path));
        loaded->console = new_console(*loaded, loaded->storage);
        loaded->screens.set_layout(n3ds_options::screen_layout());
        game = std::move(loaded);
        n3ds_input::announce();
        declare_memory_map(*game->console);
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

// Une console neuve ; la sauvegarde et la carte SD restent.
void retro_reset(void) {
    if (!game) return;
    try {
        import_save_once();
        replace_console(new_console(*game, game->storage));
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "redémarrage refusé", error.what());
    }
}
void retro_run(void) {
    if (!game) return;
    try {
        import_save_once();
        if (poll_cb) poll_cb();
        update_layout();
        run_console();
        export_save();
        send_picture();
        if ((wanted_av() & RETRO_AV_ENABLE_AUDIO) != 0) send_sound();
    } catch (const std::exception& error) {
        // Jamais d'exception à travers l'ABI C.
        log_failure(RETRO_LOG_ERROR, "image interrompue", error.what());
    }
}

std::size_t retro_serialize_size(void) { return game ? state_capacity() : 0; }
bool retro_serialize(void* data, std::size_t size) {
    if (!game || !data || size < state_capacity() || game->stopped) return false;
    try {
        import_save_once();
        StatePacker packer{static_cast<std::uint8_t*>(data), state_capacity(), 1};
        if (packer.add(game->console->save_state())) return true;
        log_line(RETRO_LOG_WARN, "état instantané trop grand");
        show_message(std::string{name} + " : trop de fichiers sur la carte SD pour un état instantané");
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "état impossible", error.what());
    }
    return false;
}
// L'état est lu dans une console neuve, qui ne remplace l'ancienne qu'une fois
// l'état accepté. Ses sauvegardes deviennent alors celles du jeu.
bool retro_unserialize(const void* data, std::size_t size) {
    if (!game || !data) return false;
    try {
        const auto states = unpack_states(static_cast<const std::uint8_t*>(data), size, 1);
        if (!states) return false;
        auto storage = std::make_shared<n3ds::Storage>();
        auto console = new_console(*game, storage);
        console->load_state(states->front());
        console->set_local_time(host_time());
        replace_console(std::move(console));
        game->storage = std::move(storage);
        game->pending_save_import = false;
        game->save.forget();
        export_save();
        return true;
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_WARN, "état refusé", error.what());
        return false;
    }
}
void retro_cheat_reset(void) {
    if (game) game->cheats.clear();
}
// Une entrée du menu : un code Action Replay 3DS, ses lignes séparées par '+', des
// espaces ou des retours à la ligne. Un code refusé dit pourquoi, à l'écran et dans
// le journal ; sa place reste vide.
void retro_cheat_set(unsigned index, bool enabled, const char* code) {
    if (!game) return;
    try {
        game->cheats.set(index, enabled && code && *code, code ? code : "");
    } catch (const ravenemu::ActionReplayError& error) {
        report_refused_cheat(index, error.what());
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "codes de triche non appliqués", error.what());
    }
}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

void* retro_get_memory_data(unsigned id) { return memory(id).data(); }
std::size_t retro_get_memory_size(unsigned id) { return memory(id).size(); }

} // extern "C"
