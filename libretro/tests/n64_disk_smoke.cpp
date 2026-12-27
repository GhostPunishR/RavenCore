#include <libretro.h>

#include "check.hpp"
#include "n64_program.hpp"
#include "test_disk.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

/**
 * Le 64DD de RavenN64 par sa seule interface Libretro : un disque seul, puis un
 * disque et une cartouche. Le programme montre au premier point un octet de son
 * deuxième bloc, au deuxième un secteur de la partie que le joueur garde, puis
 * écrit un autre secteur de cette partie.
 */
namespace {

using ravenemu::testing::check;
using namespace ravenemu::n64::testing;

constexpr std::uint32_t work = 0x00180000;
constexpr std::size_t console_save = 264'224;
constexpr unsigned disk_save_type = 0x105;
// La piste 465 ouvre la partie à écrire ; ses blocs y sont dans l'ordre 1443, 1442.
constexpr std::uint32_t written_track = 465;
constexpr std::size_t written_sector = 192;
constexpr std::size_t written_block_size = 85 * written_sector;

struct DiskProgram : N64Program {
    static constexpr unsigned drive = audio; // ce programme n'a pas de son

    void registers() {
        load(cartridge, 0xA4600000);
        load(drive, 0xA5000000);
    }
    // Le bus porte encore l'écriture précédente : une lecture rendrait ce mot.
    void write(int offset, std::uint32_t value) {
        store(drive, offset, value);
        wait_for(cartridge, 0x10, 3, false);
    }
    // Attend qu'un de ces bits soit levé, ou qu'ils soient tous baissés.
    void wait_for(unsigned base, int offset, std::uint32_t bits, bool raised) {
        load(t1, bits);
        add(mips::lw(t0, base, offset));
        add(mips::nop);
        add(mips::special(and_, t0, t0, t1));
        add(raised ? mips::beq(t0, zero, -4) : mips::immediate(0x05, zero, t0, -4)); // BEQ, BNE
        add(mips::nop);
    }
    void seek(std::uint32_t command, std::uint32_t track) {
        write(0x500, track << 16U);
        write(0x508, command);
        wait_for(drive, 0x508, 0x02000000, true);
        write(0x510, 0x01000000);
    }
    void begin_transfer(std::uint32_t settings) {
        write(0x528, static_cast<std::uint32_t>(written_sector - 1) << 16U);
        write(0x510, 0x10000000);
        write(0x510, 0x80000000 | settings);
        wait_for(drive, 0x508, 0x40000000, true);
    }
    void copy(int direction) {
        store(cartridge, 0x00, work);
        store(cartridge, 0x04, 0x05000400);
        store(cartridge, direction, static_cast<std::uint32_t>(written_sector - 1));
        wait_for(cartridge, 0x10, 3, false);
    }
    void show(std::uint32_t source, int pixel) {
        load(t1, 0xA0000000 + source);
        add(mips::lw(reply, t1, 0));
        add(mips::nop);
        add(mips::sw(reply, pixels, 4 * pixel));
    }
};

std::vector<std::uint32_t> program() {
    DiskProgram it;
    it.registers();
    it.show_picture();
    it.show((disk_program_address & 0x1FFFFFFFU) + 232 * 85 + 4, 0);
    it.write(0x520, 0xAAAA0000);
    it.wait_for(DiskProgram::drive, 0x508, 0x00800000, false);
    it.seek(0x00010001, written_track);
    it.begin_transfer(0x40000000);
    it.copy(0x0C);
    it.show(work + 4, 1);
    it.seek(0x00020001, written_track);
    for (int at = 0; at < static_cast<int>(written_sector); at += 4) {
        it.load(DiskProgram::t1, 0xA0000000 + work);
        it.store(DiskProgram::t1, at, 0x77777777);
    }
    it.begin_transfer(0x005A0000);
    it.copy(0x08);
    it.wait_for(DiskProgram::drive, 0x508, 0x40000000, true);
    it.show(work, 2);
    return it.code;
}

std::vector<std::uint32_t> frame;
std::vector<retro_subsystem_info> subsystems;
std::string last_message;
std::string system_directory;

bool environment(unsigned command, void* value) {
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: last_message = static_cast<const retro_message*>(value)->msg; return true;
    case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
        for (auto* info = static_cast<const retro_subsystem_info*>(value); info->desc; ++info) subsystems.push_back(*info);
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *static_cast<const char**>(value) = system_directory.c_str();
        return true;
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
bool load(const std::vector<std::uint8_t>& image) {
    const retro_game_info info{nullptr, image.data(), image.size(), nullptr};
    return retro_load_game(&info);
}
std::uint8_t* memory(unsigned type) { return static_cast<std::uint8_t*>(retro_get_memory_data(type)); }

// Ce que montre un mot de 32 bits lu tel quel : sans son dernier octet.
constexpr std::uint32_t shown(std::size_t block, std::size_t at) {
    return (std::uint32_t{disk_byte(block, at)} << 16U) | (std::uint32_t{disk_byte(block, at + 1)} << 8U) | disk_byte(block, at + 2);
}

void subsystem_test() {
    const auto& info = subsystems.back();
    check(info.num_roms == 2 && std::string{info.ident} == "n64dd", "un jeu et un disque");
    check(std::string{info.roms[0].valid_extensions} == "z64|n64|v64" && std::string{info.roms[1].valid_extensions} == "ndd", "extensions");
    check(std::string{info.roms[1].memory[0].extension} == "ram" && info.roms[1].memory[0].type == disk_save_type, "la partie écrite a son fichier");
}

void lone_disk_test() {
    check(!load(std::vector<std::uint8_t>(disk_image_size)), "un disque vide est refusé");
    check(last_message.find("disque 64DD") != std::string::npos, "et le joueur sait pourquoi");
    const auto image = build_disk(japanese_disk, program());
    check(load(image), "disque chargé");
    check(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == console_save + written_size, "les sauvegardes de la console, puis celles du disque");
    check(retro_get_memory_size(disk_save_type) == 0 && !memory(disk_save_type), "dans un seul fichier");
    auto* written = memory(RETRO_MEMORY_SAVE_RAM) + console_save;
    check(written[7] == disk_byte(first_written_block, 7), "au départ, ce que contient l'image");
    // Le frontend y met le fichier du joueur : le bloc 1443 est à lui.
    std::fill_n(written + written_block_size, written_block_size, std::uint8_t{0x5C});
    run(60);
    check(frame[0] == shown(25, 4), "le programme et sa suite sont chargés");
    check(frame[1] == 0x5C5C5C, "la sauvegarde du joueur, lue sur le disque");
    check(frame[2] == 0x777777, "un secteur est écrit");
    check(written[0] == 0x77 && written[written_sector - 1] == 0x77 && written[written_sector] == disk_byte(first_written_block, written_sector),
          "ce que le jeu écrit revient au fichier");
    check(memory(RETRO_MEMORY_SAVE_RAM) + console_save == written, "à la même adresse");

    std::vector<std::uint8_t> state(retro_serialize_size());
    check(retro_serialize(state.data(), state.size()), "état écrit");
    run(5);
    check(retro_unserialize(state.data(), state.size()), "état relu");
    run(1);
    check(written[0] == 0x77 && frame[2] == 0x777777, "le disque ne change pas");
    retro_reset();
    run(1);
    check(written[0] == 0x77, "ni au redémarrage");
    run(60);
    check(frame[2] == 0x777777, "et le programme reprend du début");
}

void disk_and_cartridge_test() {
    const auto rom = build_rom(program());
    const auto disk = build_disk();
    const std::vector<retro_game_info> games{{nullptr, rom.data(), rom.size(), nullptr}, {nullptr, disk.data(), disk.size(), nullptr}};
    check(!retro_load_game_special(subsystems.back().id, games.data(), 1), "il manque le disque");
    check(!retro_load_game_special(subsystems.back().id, std::vector{games[0], games[0]}.data(), 2), "une cartouche n'est pas un disque");
    check(retro_load_game_special(subsystems.back().id, games.data(), games.size()), "chargés ensemble");
    check(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == console_save && retro_get_memory_size(disk_save_type) == written_size, "deux fichiers");
    std::fill_n(memory(disk_save_type) + written_block_size, written_block_size, std::uint8_t{0x3A});
    run(60);
    check(frame[1] == 0x3A3A3A, "la cartouche lit le disque");
    check(memory(disk_save_type)[0] == 0x77, "et y écrit");
}

// Le programme de la mémoire du lecteur, quand le joueur l'a fournie, démarre
// avant celui du disque.
void drive_memory_test() {
    const auto directory = std::filesystem::temp_directory_path() / "ravenn64_disk_smoke";
    std::filesystem::create_directories(directory);
    system_directory = directory.string();
    N64Program shows;
    shows.show_picture();
    shows.load(N64Program::t1, 0x00ABCDEF << 8U);
    shows.add(mips::sw(N64Program::t1, N64Program::pixels, 0));
    auto image = build_rom(shows.code, 'J', 0x400000);
    put32(image, 0x1010, 0x2129FFF8);
    image[0x9FF00] = 0xC3;
    const auto file = directory / "64DD_IPL.bin";
    std::ofstream{file, std::ios::binary}.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    const bool started = load(build_disk(japanese_disk, program()));
    run(5);
    const bool shown_first = frame[0] == 0xABCDEF;
    // Elle est japonaise : un disque américain s'en passe.
    const bool american = load(build_disk(american_disk, program()));
    run(5);
    const bool skipped = frame[0] == shown(25, 4);
    std::filesystem::remove(file);
    std::filesystem::remove(directory);
    check(started && shown_first, "la mémoire du lecteur démarre");
    check(american && skipped, "sauf si elle est d'une autre région");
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
        lone_disk_test();
        disk_and_cartridge_test();
        drive_memory_test();
        retro_unload_game();
        retro_deinit();
    } catch (const std::exception& error) {
        std::cerr << "RavenN64, 64DD : " << error.what() << '\n';
        return 1;
    }
    std::cout << "RavenN64 64DD smoke test passed\n";
    return 0;
}
