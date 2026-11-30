#include "gameboy/game.hpp"

#include "gameboy/achievements.hpp"
#include "gameboy/cheats.hpp"
#include "gameboy/input.hpp"
#include "gameboy/options.hpp"
#include "gameboy/sensors.hpp"
#if defined(RAVENEMU_LIBRETRO_GBC)
#include <ravenemu/gbc/core.hpp>
#endif

#include <algorithm>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

namespace ravenemu::libretro {

namespace {

// Premier des fichiers du dossier système qui existe et a l'une des tailles
// attendues ; vide sinon. Un fichier d'une autre taille est ignoré, et le
// journal dit pourquoi.
std::vector<std::uint8_t> read_system_file(std::initializer_list<const char*> files,
                                           std::initializer_list<std::size_t> sizes, const std::string& what) {
    const char* directory = nullptr;
    if (!env_cb || !env_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &directory) || !directory || !*directory)
        return {};
    const auto largest = std::max(sizes);
    for (const char* file : files) {
        const auto path = std::string(directory) + "/" + file;
        std::ifstream input(path, std::ios::binary);
        if (!input) continue;
        std::vector<std::uint8_t> image(largest + 1);
        input.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(image.size()));
        image.resize(static_cast<std::size_t>(input.gcount()));
        if (std::find(sizes.begin(), sizes.end(), image.size()) != sizes.end()) {
            log_line(RETRO_LOG_INFO, what + " : " + path);
            return image;
        }
        log_line(RETRO_LOG_WARN, what + " : fichier ignoré, taille inattendue : " + path);
    }
    return {};
}
#if !defined(RAVENEMU_LIBRETRO_GBA)
// Boot ROM du dossier système, si l'option le permet ; sinon RavenCore démarre
// le jeu dans l'état où la boot ROM l'aurait laissé.
std::vector<std::uint8_t> read_boot_rom(std::initializer_list<const char*> files,
                                        std::initializer_list<std::size_t> sizes) {
    if (option_is(RAVENEMU_OPTION("boot_rom"), "disabled")) return {};
    return read_system_file(files, sizes, "boot ROM");
}
#endif
} // namespace

#if defined(RAVENEMU_LIBRETRO_GBC)
namespace {
// La console du jeu : la Game Boy Color, comme son nom, sauf choix contraire.
// « Selon le jeu » lit l'en-tête comme RavenCore : 0x80 ou 0xC0 en 0x143, le
// jeu connaît la Game Boy Color.
ravenemu::gbc::HardwareModel hardware_for(std::span<const std::uint8_t> rom) {
    using ravenemu::gbc::HardwareModel;
    const auto flag = rom.size() > 0x143 ? rom[0x143] : 0;
    const bool color = flag == 0x80 || flag == 0xc0;
    const char* value = option("ravenemu_gbc_hardware");
    const std::string_view choice = value ? value : "gbc";
    if (choice == "gb") return HardwareModel::dmg;
    if (choice == "gba") return HardwareModel::agb;
    if (choice == "auto") return color ? HardwareModel::cgb : HardwareModel::dmg;
    if (choice == "auto_gba") return color ? HardwareModel::agb : HardwareModel::dmg;
    return HardwareModel::cgb;
}
} // namespace
// Chaque console a sa boot ROM ; celle de la GBA ne diffère de celle de la
// GBC que par ce qu'elle laisse dans B.
std::unique_ptr<ravenemu::Core> new_core(std::span<const std::uint8_t> rom) {
    using ravenemu::gbc::HardwareModel;
    const auto hardware = hardware_for(rom);
    auto boot = hardware == HardwareModel::dmg ? read_boot_rom({"dmg_boot.bin", "gb_bios.bin"}, {0x100})
              : hardware == HardwareModel::agb ? read_boot_rom({"agb_boot.bin"}, {0x800, 0x900})
                                               : read_boot_rom({"cgb_boot.bin", "gbc_bios.bin"}, {0x800, 0x900});
    return ravenemu::gbc::make_core(hardware, boot);
}
#else
// Le vrai BIOS, si l'option le demande et que gba_bios.bin est là ; sinon le
// BIOS réécrit de RavenCore, et un message dit pourquoi.
std::unique_ptr<ravenemu::Core> new_core(std::span<const std::uint8_t>) {
    auto machine = ravenemu::make_gba_core(std::nullopt);
    const bool skip_intro = option_is("ravenemu_gba_bios", "skip_intro");
    if (!skip_intro && !option_is("ravenemu_gba_bios", "enabled")) return machine;
    const auto bios = read_system_file({"gba_bios.bin"}, {0x4000}, "BIOS GBA");
    if (bios.empty()) show_message("gba_bios.bin (16 Kio) absent du dossier système : BIOS de RavenCore");
    else machine->set_gba_bios(bios, skip_intro);
    return machine;
}
#endif

// SAVE_RAM is the copy the frontend persists, so mirroring the battery there
// counts as saving it: copy only when the game changed it (a full copy cost up
// to 75 us per frame with an MBC6's 1 MiB flash), then acknowledge that
// generation. The MBC3 clock footer is refreshed with each copy; between two
// copies its registers and timestamp stay consistent, which is all a reload needs.
void update_save_ram() {
    for (auto& player : players) {
        if (player.save_ram.empty() || !player.core->battery_ram_dirty()) continue;
        auto state = player.core->snapshot_battery_ram();
        if (!state || state->data.size() != player.save_ram.size()) continue;
        std::copy(state->data.begin(), state->data.end(), player.save_ram.begin());
        player.core->acknowledge_battery_ram_saved(state->generation);
    }
}
/* Libretro frontends restore battery files into SAVE_RAM after load_game.
 * Apply this initial write before the first emulated frame or serialization. */
void import_save_ram_once() {
    for (auto& player : players) {
        if (!player.pending_save_import) continue;
        player.pending_save_import = false;
        if (!player.save_ram.empty() && player.save_ram != player.initial_save_ram)
            player.core->load_rom(player.rom, player.save_ram);
        player.initial_save_ram.clear();
    }
}
void clear_game() {
    // Never leave a gamepad motor running after the game that started it.
    for (std::size_t port = 0; port < players.size(); ++port)
        if (rumble_cb && players[port].rumble_on) rumble_cb(static_cast<unsigned>(port), RETRO_RUMBLE_STRONG, 0);
    rumble_cb = nullptr;
    switch_device_sensors({});
    acceleration_norm = 0.0f;
    cable.reset();
    core = nullptr;
    players.clear();
    output_frame.clear();
    state_capacity = 0;
    achievement_ram.clear();
    achievement_sizes = {};
    blend_history.clear();
    run_error_logged = false;
}
// One game per player; two are joined by a link cable.
bool load_players(std::span<const retro_game_info> games) {
    clear_game();
    if (!env_cb) return false;
    for (const auto& game : games) {
        if (!game.data || !game.size) {
            report_load_failure("aucune donnée de jeu reçue");
            return false;
        }
    }
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        report_load_failure("le frontend refuse les pixels XRGB8888");
        return false;
    }
    std::size_t index = 0;
    try {
        // A state: "RVL", the number of players, then each one's length and state.
        state_capacity = 4;
        players.resize(games.size());
        for (index = 0; index < games.size(); ++index) {
            auto& player = players[index];
            const auto* bytes = static_cast<const std::uint8_t*>(games[index].data);
            player.rom.assign(bytes, bytes + games[index].size);
            player.core = new_core(player.rom);
            apply_options(*player.core);
            player.core->load_rom(player.rom, {});
            player.native_frame.resize(player.core->video_spec().pixel_count());
            if (player.core->has_battery_ram()) {
                const auto battery = player.core->snapshot_battery_ram();
                if (battery) {
                    player.save_ram = battery->data;
                    player.initial_save_ram = player.save_ram;
                    player.pending_save_import = true;
                }
            }
            const auto state_bytes = player.core->save_state().size();
            if (state_bytes > std::numeric_limits<std::uint32_t>::max() / 4 - 65540ULL)
                throw std::runtime_error("Save state exceeds limits");
            state_capacity += 4 + state_bytes + 65536U;
            player.sensors = player.core->cartridge_sensors();
            output_frame.resize(output_frame.size() + player.native_frame.size());
        }
        if (players.size() > 1) {
            std::vector<ravenemu::Core*> consoles;
            for (auto& player : players) consoles.push_back(player.core.get());
            cable = ravenemu::connect_link_cable(consoles);
        }
        core = players.front().core.get();
        apply_cheats();
        switch_device_sensors({});
        sensor_interface = {};
        env_cb(RETRO_ENVIRONMENT_GET_SENSOR_INTERFACE, &sensor_interface);
        update_device_sensors();
        set_input_descriptors();
        declare_achievement_memory();
        retro_rumble_interface rumble{};
        if (env_cb(RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE, &rumble)) rumble_cb = rumble.set_rumble_state;
        can_dupe = false;
        env_cb(RETRO_ENVIRONMENT_GET_CAN_DUPE, &can_dupe);
        return true;
    } catch (const std::exception& error) {
        clear_game();
        try {
            report_load_failure(games.size() > 1 && index < games.size()
                                    ? "joueur " + std::to_string(index + 1) + " : " + error.what()
                                    : std::string(error.what()));
        } catch (const std::exception&) {
            log_failure(RETRO_LOG_ERROR, "jeu refusé", error.what());
        }
        return false;
    }
}
std::vector<std::uint8_t>* save_ram_of(unsigned id) {
    if (players.size() == 1 && id == RETRO_MEMORY_SAVE_RAM) return &players.front().save_ram;
    if (players.size() > 1 && id >= link_save_ram && id - link_save_ram < players.size())
        return &players[id - link_save_ram].save_ram;
    return nullptr;
}

} // namespace ravenemu::libretro
