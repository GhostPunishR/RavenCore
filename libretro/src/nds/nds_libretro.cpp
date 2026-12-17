// RavenNDS : le cœur Libretro du Nintendo DS. Un adaptateur à part de celui
// de RavenGBC et RavenGBA (gameboy/), sur la machine DS de RavenCore,
// démarrée directement, sans BIOS ni firmware de Nintendo.
// - Image : les deux écrans l'un sous l'autre, 256 × 384 en XRGB8888.
// - Son : stéréo à 32 728,5 Hz (1024 périodes système).
// - Manette : la croix, A, B, X, Y, L, R, Start et Select du DS ; deux
//   directions opposées ne s'appuient pas ensemble, comme sur la console.
// - Écran tactile : le pointeur du frontend (écran du téléphone ou souris)
//   sur l'écran du bas.
// - Couvercle : L2 le ferme ou l'ouvre, à chaque appui (read_lid).
// - Horloge : la date et l'heure de l'appareil au chargement du jeu.
// - Codes de triche : Action Replay DS, exécutés au début de chaque V-Blank
//   (cheats/action_replay.hpp).
// - RetroAchievements : la RAM principale et la DTCM, aux adresses de la
//   carte DS de rcheevos (declare_memory_map).
#include "common/frontend.hpp"
#include "common/state_container.hpp"

#include <libretro.h>

#include "cheats/action_replay.hpp"
#include "machine/machine.hpp"
#include "nds/options.hpp"
#include "nds/screens.hpp"

#ifndef RAVENEMU_VERSION
#error "RAVENEMU_VERSION comes from the CMake project version"
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <exception>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ravenemu::libretro;

namespace {

namespace nds = ravenemu::nds;

constexpr const char* name = "RavenNDS";
constexpr unsigned screen_width = Screens::screen_width, screen_height = Screens::screen_height;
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
// Un état (common/state_container.hpp) : "RVL1", sa longueur (32 bits,
// petit-boutiste), l'état de la machine, puis des zéros. Sa taille ne varie
// pas pendant le jeu : celle d'un
// état neuf, plus la puce de sauvegarde, plus une marge pour les parties de
// taille variable (polygones et sommets de la 3D, FIFO, environ 540 Kio au plus)
// et pour la Wi-Fi, écrite dès que le jeu s'en sert (12,3 Kio).
constexpr std::size_t state_header = 8;
constexpr std::size_t state_margin = std::size_t{1} << 20U;

struct Game {
    std::unique_ptr<nds::Machine> machine;
    std::vector<std::uint8_t> save_ram = std::vector<std::uint8_t>(save_capacity, 0xff);
    // Le frontend recopie le fichier de sauvegarde dans SAVE_RAM après le
    // chargement : la puce le reçoit avant la première image.
    bool pending_save_import = true;
    std::size_t state_capacity = 0;
    bool run_error_logged = false;
    Screens screens;
    bool lid_button = false;  // L2 tenu à l'image précédente
    // Les codes du menu du frontend : ils restent après un redémarrage ou un
    // état relu, qui remplacent la machine.
    nds::ActionReplay cheats;
};
std::unique_ptr<Game> game;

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

// Une machine neuve sur la ROM, dans la langue choisie, avec ou sans le fil du
// rendu 3D, la puce de sauvegarde adossée à SAVE_RAM, l'horloge à l'heure de
// l'appareil.
std::unique_ptr<nds::Machine> new_machine(nds::SharedRom rom, const std::vector<std::uint8_t>& save_ram) {
    auto machine = std::make_unique<nds::Machine>(std::move(rom), nds_options::user_settings());
    machine->hw.render_thread.set_threaded(nds_options::render_thread());
    machine->hw.card.save().set_backing(save_ram);
    machine->set_date_time(host_date_time());
    return machine;
}

// Une machine neuve qui partage la ROM d'une autre, sans la recopier, et
// reprend son empreinte (sans elle, un état relu recalculerait le SHA-256 de
// toute la ROM).
std::unique_ptr<nds::Machine> machine_like(const nds::Machine& current, const std::vector<std::uint8_t>& save_ram) {
    auto machine = new_machine(current.hw.card.shared_rom(), save_ram);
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
// Après un état relu, sa puce devient la sauvegarde. Une puce déjà détectée
// (données présentes) remplit SAVE_RAM, 0xFF au-delà, et la machine reprend ce
// contenu pour une détection qui reprendrait (Flash provisoire qui devient une
// EEPROM) ; sans cela, elle reprendrait la sauvegarde d'avant l'état. Un état
// d'avant toute détection laisse SAVE_RAM tel quel : la puce le prendra.
void adopt_restored_chip(nds::SaveMemory& chip) {
    const auto data = chip.data();
    if (!data.empty()) {
        const auto copied = std::min(data.size(), game->save_ram.size());
        std::copy_n(data.begin(), copied, game->save_ram.begin());
        std::fill(game->save_ram.begin() + static_cast<std::ptrdiff_t>(copied), game->save_ram.end(), std::uint8_t{0xff});
        chip.set_backing(game->save_ram);
    }
    chip.clear_dirty();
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

// Crayon posé là où le pointeur appuie, s'il est sur l'écran du bas et que
// le couvercle est ouvert.
void read_touch(nds::Machine& machine) {
    if (machine.lid_closed() || input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) == 0) {
        machine.set_touch(false);
        return;
    }
    const auto point = game->screens.touch_point(input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X),
                                                 input_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y));
    if (point) machine.set_touch(true, point->x, point->y);
    else machine.set_touch(false);
}

// Géométrie de l'image pour la disposition des écrans.
retro_game_geometry geometry(const Screens& screens) {
    retro_game_geometry shape{};
    shape.base_width = screens.width();
    shape.base_height = screens.height();
    shape.max_width = Screens::max_width;
    shape.max_height = Screens::max_height;
    shape.aspect_ratio = static_cast<float>(screens.width()) / static_cast<float>(screens.height());
    return shape;
}
// Options changées en jeu : le rendu 3D, et la disposition, dont la nouvelle
// géométrie va au frontend.
void update_options() {
    if (!nds_options::updated()) return;
    game->machine->hw.render_thread.set_threaded(nds_options::render_thread());
    const auto layout = nds_options::screen_layout();
    if (layout == game->screens.layout()) return;
    game->screens.set_layout(layout);
    auto shape = geometry(game->screens);
    env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &shape);
}
// L2 ferme ou ouvre le couvercle à chaque appui (R2 reste libre pour le
// micro). Le couvercle suit la machine : un état relu ou un redémarrage le
// remet tel qu'il y est. L'ouverture réveille le jeu qui dort (IRQ 22).
void read_lid(nds::Machine& machine) {
    const auto held = input_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2) != 0;
    if (held && !game->lid_button) {
        const auto closed = !machine.lid_closed();
        machine.set_lid_closed(closed);
        show_message(closed ? "Couvercle fermé (L2 pour l'ouvrir)" : "Couvercle ouvert");
    }
    game->lid_button = held;
}
void read_input(nds::Machine& machine) {
    if (!input_cb) return;
    read_lid(machine);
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
    static const std::array<retro_input_descriptor, 17> descriptors{{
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
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, "Close/Open Lid"},
        {0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X, "Touch X"},
        {0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y, "Touch Y"},
        {0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED, "Touch"},
        {0, 0, 0, 0, nullptr},
    }};
    env_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, const_cast<retro_input_descriptor*>(descriptors.data()));
}

// La carte mémoire du DS pour RetroAchievements (rcheevos, consoleinfo.c) :
// la RAM principale à 0x02000000 et la DTCM à 0x0E000000. Cette seconde
// adresse est une convention de rcheevos : sur la console, le jeu place la
// DTCM où il veut (CP15). Les deux tampons gardent leur adresse jusqu'au
// déchargement du jeu : la machine qui en remplace une autre les reprend
// (Machine::take_memory_of).
void declare_memory_map(nds::Machine& machine) {
    const auto ram = machine.main_ram();
    const auto dtcm = machine.dtcm();
    std::array<retro_memory_descriptor, 2> descriptors{};
    descriptors[0].flags = RETRO_MEMDESC_SYSTEM_RAM;
    descriptors[0].ptr = ram.data();
    descriptors[0].start = 0x0200'0000;
    descriptors[0].len = ram.size();
    descriptors[1].flags = RETRO_MEMDESC_SYSTEM_RAM;
    descriptors[1].ptr = dtcm.data();
    descriptors[1].start = 0x0e00'0000;
    descriptors[1].len = dtcm.size();
    retro_memory_map map{descriptors.data(), static_cast<unsigned>(descriptors.size())};
    env_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
}
// La machine neuve remplace l'ancienne en reprenant ses tampons de mémoire.
void replace_machine(std::unique_ptr<nds::Machine> machine) {
    machine->take_memory_of(*game->machine);
    game->machine = std::move(machine);
}
// La mémoire que le frontend lit et écrit : la puce de sauvegarde
// (SAVE_RAM) et la RAM principale (SYSTEM_RAM), toutes deux à adresse fixe
// jusqu'au déchargement du jeu.
std::span<std::uint8_t> memory(unsigned id) {
    if (!game) return {};
    if (id == RETRO_MEMORY_SAVE_RAM) return game->save_ram;
    if (id == RETRO_MEMORY_SYSTEM_RAM) return game->machine->main_ram();
    return {};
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
} // namespace

const char* ravenemu::libretro::core_name() noexcept { return name; }

extern "C" {

void retro_set_environment(retro_environment_t callback) {
    env_cb = callback;
    if (!env_cb) return;
    retro_log_callback logging{};
    log_cb = env_cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging) ? logging.log : nullptr;
    // La carte mémoire déclarée avec chaque jeu (declare_memory_map).
    bool achievements = true;
    env_cb(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &achievements);
    nds_options::declare();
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
    info->geometry = geometry(game ? game->screens : Screens{});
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
        loaded->machine = new_machine(std::make_shared<const std::vector<std::uint8_t>>(rom.begin(), rom.end()), loaded->save_ram);
        const auto state_bytes = loaded->machine->save_state().size();
        if (state_bytes > std::numeric_limits<std::uint32_t>::max() - save_capacity - state_margin - state_header)
            throw std::runtime_error("état instantané trop grand");
        loaded->state_capacity = state_header + state_bytes + save_capacity + state_margin;
        loaded->screens.set_layout(nds_options::screen_layout());
        declare_memory_map(*loaded->machine);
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
        replace_machine(machine_like(*game->machine, game->save_ram));
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "redémarrage refusé", error.what());
    }
}
void retro_run(void) {
    if (!game) return;
    try {
        import_save_ram_once();
        if (poll_cb) poll_cb();
        update_options();
        auto& machine = *game->machine;
        read_input(machine);
        machine.run_frame();
        game->cheats.run(machine);
        update_save_ram();
        const int av = wanted_av();
        if (video_cb) {
            // Couvercle fermé, ou console en veille : les écrans sont éteints.
            const auto dark = machine.lid_closed() || machine.asleep();
            const auto image = dark ? game->screens.blank() : game->screens.compose(machine.frame());
            video_cb(image.pixels, image.width, image.height, image.width * sizeof(std::uint32_t));
        }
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
        StatePacker packer{static_cast<std::uint8_t*>(data), game->state_capacity, 1};
        if (!packer.add(state)) {
            log_line(RETRO_LOG_WARN, "état instantané plus grand que prévu");
            return false;
        }
        return true;
    } catch (const std::exception&) {
        return false;
    }
}
// L'état est lu dans une machine neuve, qui ne remplace l'ancienne qu'une
// fois l'état accepté. La puce de l'état devient la sauvegarde (adopt_restored_chip).
bool retro_unserialize(const void* data, std::size_t size) {
    if (!game || !data) return false;
    try {
        const auto states = unpack_states(static_cast<const std::uint8_t*>(data), size, 1);
        if (!states) return false;
        import_save_ram_once();
        auto machine = machine_like(*game->machine, game->save_ram);
        machine->load_state(states->front());
        replace_machine(std::move(machine));
        adopt_restored_chip(game->machine->hw.card.save());
        return true;
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_WARN, "état refusé", error.what());
        return false;
    }
}
void retro_cheat_reset(void) {
    if (game) game->cheats.clear();
}
// Une entrée du menu : un code Action Replay DS, ses lignes séparées par '+',
// des espaces ou des retours à la ligne. Un code refusé dit pourquoi, à
// l'écran et dans le journal ; sa place reste vide.
void retro_cheat_set(unsigned index, bool enabled, const char* code) {
    if (!game) return;
    try {
        game->cheats.set(index, enabled && code && *code, code ? code : "");
    } catch (const nds::ActionReplayError& error) {
        try {
            const auto number = std::to_string(index + 1);
            log_line(RETRO_LOG_WARN, "code de triche " + number + " refusé : " + error.what());
            show_message(std::string(name) + " : code de triche " + number + " refusé (" + error.what() + ")");
        } catch (const std::exception&) {
        }
    } catch (const std::exception& error) {
        log_failure(RETRO_LOG_ERROR, "codes de triche non appliqués", error.what());
    }
}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

void* retro_get_memory_data(unsigned id) { return memory(id).data(); }
std::size_t retro_get_memory_size(unsigned id) { return memory(id).size(); }

} // extern "C"
