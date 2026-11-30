// Interface C de RavenGBC et RavenGBA : chaque fonction Libretro délègue aux
// composants de l'adaptateur (adapter.hpp).
#include "gameboy/achievements.hpp"
#include "gameboy/adapter.hpp"
#include "gameboy/audio.hpp"
#include "gameboy/cheats.hpp"
#include "gameboy/game.hpp"
#include "gameboy/input.hpp"
#include "gameboy/options.hpp"
#include "gameboy/sensors.hpp"
#include "gameboy/video.hpp"
#include "common/state_container.hpp"

#include <libretro.h>
#ifndef RAVENEMU_VERSION
#error "RAVENEMU_VERSION comes from the CMake project version"
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <vector>

using namespace ravenemu::libretro;

const char* ravenemu::libretro::core_name() noexcept { return name; }

extern "C" {

void retro_set_environment(retro_environment_t callback) {
    env_cb = callback;
    // The memory map declared with each game exposes the RetroAchievements
    // address space (see declare_achievement_memory).
    bool achievements = true;
    if (!env_cb) return;
    retro_log_callback logging{};
    log_cb = env_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging) ? logging.log : nullptr;
    env_cb(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &achievements);
    // Never let an allocation failure cross the C ABI.
    try {
        declare_options();
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "options non déclarées", error.what());
    }
    // Two games joined by a link cable, offered by RetroArch's Load Content
    // menu once the core is loaded.
    static const std::array<retro_subsystem_memory_info, 2> saves{{{"srm", link_save_ram}, {"srm", link_save_ram + 1}}};
    static const std::array<retro_subsystem_rom_info, 2> roms{{
        {"Jeu du joueur 1", extensions, false, false, true, &saves[0], 1},
        {"Jeu du joueur 2", extensions, false, false, true, &saves[1], 1},
    }};
    static const std::array<retro_subsystem_info, 2> subsystems{{
        {"Deux joueurs (câble link)", "link", roms.data(), static_cast<unsigned>(roms.size()), link_subsystem},
        {},
    }};
    env_cb(RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO, const_cast<retro_subsystem_info*>(subsystems.data()));
}
void retro_set_video_refresh(retro_video_refresh_t callback) { video_cb = callback; }
void retro_set_audio_sample(retro_audio_sample_t callback) { sample_cb = callback; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) { batch_cb = callback; }
void retro_set_input_poll(retro_input_poll_t callback) { poll_cb = callback; }
void retro_set_input_state(retro_input_state_t callback) { input_cb = callback; }
void retro_set_controller_port_device(unsigned, unsigned) {}
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_init(void) {}
void retro_deinit(void) { clear_game(); }

void retro_get_system_info(struct retro_system_info* info) {
    if (!info) return;
    info->library_name = label;
    info->library_version = RAVENEMU_VERSION;
    info->valid_extensions = extensions;
    info->need_fullpath = false;
    info->block_extract = false;
}
void retro_get_system_av_info(struct retro_system_av_info* info) {
    if (!info) return;
    const auto video = core ? core->video_spec()
                            : ravenemu::VideoSpec{static_cast<int>(width), static_cast<int>(height), fps};
    const auto shown = output_width();
    info->geometry.base_width = shown;
    info->geometry.base_height = static_cast<unsigned>(video.height);
    info->geometry.max_width = shown;
    info->geometry.max_height = static_cast<unsigned>(video.height);
    info->geometry.aspect_ratio = static_cast<float>(shown) / static_cast<float>(video.height);
    info->timing.fps = video.refresh_rate_hz;
    info->timing.sample_rate = core ? core->audio_spec().sample_rate_hz : 32768.0;
}
} // extern "C"

extern "C" {
bool retro_load_game(const struct retro_game_info* game) {
    if (!game) {
        clear_game();
        report_load_failure("aucune donnée de jeu reçue");
        return false;
    }
    return load_players({game, 1});
}
bool retro_load_game_special(unsigned type, const struct retro_game_info* games, std::size_t count) {
    if (type != link_subsystem || count != 2 || !games) {
        clear_game();
        report_load_failure("sous-système inconnu");
        return false;
    }
    return load_players({games, count});
}
void retro_unload_game(void) {
    clear_game();
    cheats.clear();
}
void retro_reset(void) {
    if (!core) return;
    try {
        import_save_ram_once();
        for (auto& player : players) player.core->reset();
        update_save_ram();
        update_rumble();
        refresh_achievement_memory(true);
    } catch (const std::exception& error) {
        // In link mode, the consoles may now be out of step: say why.
        log_failure(RETRO_LOG_ERROR, "redémarrage interrompu", error.what());
    }
}
void retro_run(void) {
    if (!core) return;
    try {
        import_save_ram_once();
        if (poll_cb) poll_cb();
        for (unsigned port = 0; port < players.size(); ++port) read_controller(players[port], port);
        update_options();
        const int av = wanted_av();
        // An image is skipped only when the frontend can show the previous one.
        const bool video = (av & RETRO_AV_ENABLE_VIDEO) != 0 || !can_dupe;
        if (cable) {
            std::array<std::span<std::int32_t>, 2> frames{};
            for (std::size_t index = 0; index < players.size(); ++index) frames.at(index) = players[index].native_frame;
            cable->run_frame(std::span(frames).first(players.size()), video);
        } else {
            core->run_frame(players.front().native_frame, video);
        }
        update_save_ram();
        update_rumble();
        refresh_achievement_memory(false);
        if (video) {
            refresh_video();
        } else if (video_cb) {
            video_cb(nullptr, output_width(), static_cast<unsigned>(core->video_spec().height), 0);
        }
        refresh_audio((av & RETRO_AV_ENABLE_AUDIO) != 0);
    } catch (const std::exception& error) {
        // Never propagate an exception through Libretro's C ABI; say it once per game.
        if (!run_error_logged) log_failure(RETRO_LOG_ERROR, "image interrompue", error.what());
        run_error_logged = true;
    }
}
std::size_t retro_serialize_size(void) { return core ? state_capacity : 0; }
// "RVL", then '1' for a game alone or '2' for two linked, then each console's
// state behind its length (32 bits, little-endian).
bool retro_serialize(void* data, std::size_t size) {
    if (!core || !data || size < state_capacity) return false;
    try {
        import_save_ram_once();
        StatePacker packer{static_cast<std::uint8_t*>(data), state_capacity, players.size()};
        for (auto& player : players)
            if (!packer.add(player.core->save_state())) return false;
        return true;
    } catch (const std::exception&) { return false; }
}
bool retro_unserialize(const void* data, std::size_t size) {
    if (!core || !data) return false;
    try {
        const auto unpacked = unpack_states(static_cast<const std::uint8_t*>(data), size, players.size());
        if (!unpacked) return false;
        const auto& states = *unpacked;
        import_save_ram_once();
        // Each console replaces its machine only once its state is read
        // whole; if player 2 refuses its state, player 1 goes back to its own.
        std::vector<std::uint8_t> before;
        if (players.size() > 1) before = core->save_state();
        for (std::size_t index = 0; index < players.size(); ++index) {
            try {
                players[index].core->load_state(states[index]);
            } catch (const std::exception&) {
                if (index > 0) core->load_state(before);
                throw;
            }
        }
        update_save_ram();
        update_rumble();
        refresh_achievement_memory(true);
        return true;
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_WARN, "état refusé", error.what());
        return false;
    }
}
void retro_cheat_reset(void) {
    cheats.clear();
    try { apply_cheats(); } catch (const std::exception&) {}
}
// One menu entry: Game Genie or GameShark codes on Game Boy, Codebreaker,
// GameShark or Action Replay codes on GBA, lines joined by '+' or spaces.
// A refused code says why, on screen and in the log.
void retro_cheat_set(unsigned index, bool enabled, const char* code) {
    if (index >= max_cheats) {
        log_line(RETRO_LOG_WARN, "code de triche " + std::to_string(index + 1) + " ignoré : trop de codes");
        return;
    }
    try {
        if (cheats.size() <= index) cheats.resize(index + 1);
        cheats[index].reset();
        if (enabled && code && *code) {
#if defined(RAVENEMU_LIBRETRO_GBA)
            constexpr auto console = ravenemu::Console::game_boy_advance;
#else
            constexpr auto console = ravenemu::Console::game_boy;
#endif
            try {
                cheats[index] = ravenemu::parse_cheat(console, code);
            } catch (const ravenemu::CheatError& error) {
                const auto number = std::to_string(index + 1);
                log_line(RETRO_LOG_WARN, "code de triche " + number + " refusé : " + error.what());
                show_message(std::string(name) + " : code de triche " + number + " refusé (" + error.what() + ")");
            }
        }
        apply_cheats();
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "codes de triche non appliqués", error.what());
    }
}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
// Battery SRAM is the only exposed mutable memory: SAVE_RAM for a game alone,
// one memory type per player when linked (see the subsystem). System memory
// reaches the frontend only through the memory map, a copy that writes cannot
// change: no misleading writable system RAM view.
void* retro_get_memory_data(unsigned id) {
    auto* save = save_ram_of(id);
    return save && !save->empty() ? save->data() : nullptr;
}
std::size_t retro_get_memory_size(unsigned id) {
    const auto* save = save_ram_of(id);
    return save ? save->size() : 0;
}
} // extern "C"
