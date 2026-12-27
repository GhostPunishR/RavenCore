#include <libretro.h>

#include "accessory_address.hpp"
#include "check.hpp"
#include "n64_program.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <string>
#include <vector>

/**
 * Le Transfer Pak de RavenN64 par sa seule interface Libretro : un jeu N64 et un
 * jeu Game Boy chargés ensemble, comme le propose le menu d'un frontend. Le
 * programme N64 allume le lecteur, montre au premier point le début de la
 * banque 1 de la ROM, au deuxième un mot de la sauvegarde, puis en écrit un autre.
 */
namespace {

using ravenemu::testing::check;
using namespace ravenemu::n64::testing;

constexpr std::uint32_t commands = 0x2000, answers = 0x2080;

struct Program : N64Program {
    // Une commande d'accessoire : cinq octets, puis les données.
    void header(std::uint32_t sizes_and_command, std::uint32_t accessory_address, std::uint32_t data) {
        const auto address = with_checksum(accessory_address);
        store(ram, commands, (sizes_and_command << 8U) | (address >> 8U));
        store(ram, commands + 4, ((address & 0xFFU) << 24U) | (data >> 8U));
    }
    void write(std::uint32_t accessory_address, std::uint8_t value) {
        const auto data = value * 0x01010101U;
        header(0x230103, accessory_address, data);
        for (int at = 8; at < 0x24; at += 4) store(ram, static_cast<int>(commands) + at, data);
        store(ram, commands + 0x24, (data & 0xFF000000U) | 0xFFFE00U);
        store(ram, commands + 0x3C, 1);
        exchange(commands, answers);
    }
    // Les quatre premiers octets lus deviennent un point de l'image.
    void show(std::uint32_t accessory_address, int pixel) {
        header(0x032102, accessory_address, 0xFFFFFFFF);
        for (int at = 8; at < 0x24; at += 4) store(ram, static_cast<int>(commands) + at, 0xFFFFFFFF);
        store(ram, commands + 0x24, 0xFFFFFE00);
        store(ram, commands + 0x3C, 1);
        exchange(commands, answers);
        add(mips::lw(reply, ram, static_cast<int>(answers) + 5 + 3)); // après l'octet de poids fort
        add(mips::nop);
        add(mips::sw(reply, pixels, 4 * pixel));
    }
};

std::vector<std::uint32_t> program() {
    Program it;
    it.show_picture();
    it.write(0x8000, 0x84);
    it.write(0xB000, 1);
    it.write(0xA000, 1);
    it.show(0xC000, 0);
    it.write(0xA000, 0);
    it.write(0xC000, 0x0A);
    it.write(0xA000, 2);
    it.show(0xE000, 1);
    it.write(0xE020, 0x77);
    return it.code;
}

// MBC5, 8 Kio de RAM à pile.
std::vector<std::uint8_t> game_boy_rom() {
    std::vector<std::uint8_t> rom(4 * 0x4000);
    std::fill_n(rom.begin() + 0x4000, 0x4000, std::uint8_t{0xAB});
    rom[0x147] = 0x1B;
    rom[0x149] = 0x02;
    return rom;
}

std::vector<std::uint32_t> frame;
std::map<std::string, std::string> option_values;
std::vector<retro_subsystem_info> subsystems;
std::string last_message;

bool environment(unsigned command, void* value) {
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: last_message = static_cast<const retro_message*>(value)->msg; return true;
    case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
        for (auto* info = static_cast<const retro_subsystem_info*>(value); info->desc; ++info) subsystems.push_back(*info);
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
std::int16_t input_state(unsigned, unsigned, unsigned, unsigned) { return 0; }

void run(unsigned frames) {
    for (unsigned index = 0; index < frames; ++index) retro_run();
}

constexpr unsigned save_type = 0x101;
std::uint8_t* game_boy_save(unsigned port = 0) { return static_cast<std::uint8_t*>(retro_get_memory_data(save_type + port)); }

bool load(const std::vector<std::uint8_t>& rom, const std::vector<std::uint8_t>& game) {
    const std::vector<retro_game_info> games{{nullptr, rom.data(), rom.size(), nullptr}, {nullptr, game.data(), game.size(), nullptr}};
    return retro_load_game_special(subsystems.at(0).id, games.data(), games.size());
}

void subsystem_test() {
    check(subsystems.size() == 4, "d'une à quatre cartouches Game Boy");
    for (std::size_t index = 0; index < subsystems.size(); ++index) {
        const auto& info = subsystems[index];
        check(info.num_roms == index + 2, "le jeu N64 en plus");
        check(std::string{info.roms[0].valid_extensions} == "z64|n64|v64" && std::string{info.roms[1].valid_extensions} == "gb|gbc", "extensions");
        check(info.roms[1].num_memory == 1 && std::string{info.roms[1].memory[0].extension} == "srm" && info.roms[1].memory[0].type == save_type,
              "la sauvegarde Game Boy a son propre fichier");
    }
}

void cartridge_test() {
    const auto rom = build_rom(program());
    check(!load(rom, std::vector<std::uint8_t>(0x10)), "cartouche Game Boy abîmée");
    check(last_message.find("cartouche Game Boy 1") != std::string::npos, "le joueur sait laquelle");
    const retro_game_info alone{nullptr, rom.data(), rom.size(), nullptr};
    check(!retro_load_game_special(subsystems[0].id, &alone, 1) && !retro_load_game_special(99, &alone, 1), "il manque une cartouche");

    check(load(rom, game_boy_rom()), "jeux chargés ensemble");
    check(retro_get_memory_size(save_type) == 0x2000 && retro_get_memory_size(save_type + 1) == 0, "une seule sauvegarde Game Boy");
    check(game_boy_save() && !game_boy_save(1) && retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) > 0, "et celle du jeu N64");
    // Le frontend y met le fichier du joueur.
    std::fill_n(game_boy_save(), 0x20, std::uint8_t{0x5C});
    run(5);
    check(frame[0] == 0xABABAB, "la ROM Game Boy, lue par le jeu N64");
    check(frame[1] == 0x5C5C5C, "la sauvegarde du joueur aussi");
    check(game_boy_save()[0x20] == 0x77 && game_boy_save()[0x3F] == 0x77 && game_boy_save()[0] == 0x5C, "ce que le jeu y écrit revient au fichier");
}

void state_test() {
    std::vector<std::uint8_t> state(retro_serialize_size());
    check(retro_serialize(state.data(), state.size()), "état écrit");
    check(retro_unserialize(state.data(), state.size()), "état relu");
    run(1);
    check(game_boy_save()[0x20] == 0x77, "la sauvegarde Game Boy revient avec lui");
    auto damaged = state;
    damaged.resize(damaged.size() / 2);
    check(!retro_unserialize(damaged.data(), damaged.size()), "état tronqué refusé");
    const auto rom = build_rom(program());
    const retro_game_info alone{nullptr, rom.data(), rom.size(), nullptr};
    check(retro_load_game(&alone) && !retro_unserialize(state.data(), state.size()), "ni sans la cartouche Game Boy");
}

void accessory_option_test() {
    option_values["ravenemu_n64_accessory_1"] = "controller_pak";
    check(load(build_rom(program()), game_boy_rom()), "jeux rechargés");
    run(5);
    check(frame[0] != 0xABABAB, "l'option l'emporte : un Controller Pak");
    option_values["ravenemu_n64_accessory_1"] = "transfer_pak";
    retro_reset();
    check(load(build_rom(program()), game_boy_rom()), "jeux rechargés");
    run(5);
    check(frame[0] == 0xABABAB, "un Transfer Pak");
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
        subsystem_test();
        cartridge_test();
        state_test();
        accessory_option_test();
        retro_unload_game();
        retro_deinit();
    } catch (const std::exception& error) {
        std::cerr << "RavenN64, Transfer Pak : " << error.what() << '\n';
        return 1;
    }
    std::cout << "RavenN64 Transfer Pak smoke test passed\n";
    return 0;
}
