#include "check.hpp"
#include "test_program.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <memory>
#include <numeric>

// Les puces de sauvegarde de la cartouche : SRAM et FlashRAM sur le bus PI, et
// la façon de les reconnaître. L'EEPROM est dans n64_accessory_test.cpp, avec le
// bus des manettes.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

constexpr std::uint32_t peripheral_registers = 0x04600000;
constexpr std::uint32_t save_chip = 0x08000000;
constexpr std::uint32_t flash_command = 0x08010000;
constexpr std::uint32_t buffer = 0x3000;

// Une console, et de quoi parler à sa puce de sauvegarde comme un jeu.
struct Console {
    explicit Console(SaveType type = SaveType::automatic, std::shared_ptr<SaveData> save = nullptr)
        : machine{build_rom(), {.save_type = type, .save = std::move(save)}} {}

    Machine machine;

    void write_register(std::uint32_t offset, std::uint32_t value) { machine.bus().write<std::uint32_t>(peripheral_registers + offset, value); }
    void finish() { write_register(0x10, 3); } // annule ce qui reste d'un DMA, et son interruption
    void store(std::uint32_t address, std::uint32_t length) {
        write_register(0x00, buffer);
        write_register(0x04, address);
        write_register(0x08, length - 1);
        finish();
    }
    void load(std::uint32_t address, std::uint32_t length) {
        std::fill_n(machine.rdram().bytes().begin() + buffer, length, std::uint8_t{0xEE});
        write_register(0x00, buffer);
        write_register(0x04, address);
        write_register(0x0C, length - 1);
        finish();
    }
    void command(std::uint32_t word) {
        machine.bus().write<std::uint32_t>(flash_command, word);
        finish();
    }
    std::uint32_t word(std::uint32_t address) { return machine.bus().read<std::uint32_t>(address); }
    std::uint8_t& byte(std::uint32_t index) { return machine.rdram().bytes()[buffer + index]; }
    void fill(std::uint32_t length, std::uint8_t first) { std::iota(&byte(0), &byte(0) + length, first); }
    bool holds(std::uint32_t length, std::uint8_t first) {
        for (std::uint32_t i = 0; i < length; ++i) {
            if (byte(i) != static_cast<std::uint8_t>(first + i)) return false;
        }
        return true;
    }
    std::uint8_t status() { return static_cast<std::uint8_t>(word(save_chip)); }
};

void sram_keeps_what_is_copied_to_it() {
    Console console;
    console.load(save_chip, 64);
    check(console.byte(0) == 0xFF && console.byte(63) == 0xFF, "une puce neuve ne contient que des 0xFF");
    console.fill(0x200, 7);
    console.store(save_chip + 0x7E00, 0x200);
    console.load(save_chip + 0x7E00, 0x200);
    check(console.holds(0x200, 7), "relu tel quel");
    check(console.word(save_chip + 0x7E04) == 0x0B0C0D0E, "et mot par mot");
    check(console.machine.save_data().cartridge()[0x7E00] == 7, "octets dans l'ordre de la console");

    console.machine.bus().write<std::uint32_t>(save_chip + 0x10, 0x01020304);
    console.finish();
    check(console.word(save_chip + 0x10) == 0x01020304, "le processeur y écrit aussi sans copie");

    // Une fois SRAM, elle ne change plus : ce mot est une donnée.
    console.command(0xE1000000);
    check(console.word(save_chip + 0x7E00) == 0x0708090A, "pas une FlashRAM");
}

void sram_banks_are_apart() {
    Console console{SaveType::sram};
    for (std::uint32_t bank = 0; bank < 4; ++bank) {
        console.fill(16, static_cast<std::uint8_t>(0x10 * bank));
        console.store(save_chip + (bank << 18U), 16);
    }
    for (std::uint32_t bank = 0; bank < 4; ++bank) {
        console.load(save_chip + (bank << 18U), 16);
        check(console.holds(16, static_cast<std::uint8_t>(0x10 * bank)), "chaque banc garde ses données");
        check(console.machine.save_data().cartridge()[bank * 0x8000] == 0x10 * bank, "bancs à la suite dans la sauvegarde");
    }
    check(console.word(save_chip + 0x8000) == 0x00010203, "un banc se répète tous les 32 Kio");
}

void flash_programs_and_erases() {
    Console console;
    console.command(0xE1000000);
    console.load(save_chip, 8);
    check(console.byte(0) == 0x11 && console.byte(1) == 0x11 && console.byte(2) == 0x80 && console.byte(3) == 0x01, "une mémoire flash");
    check(console.byte(5) == 0xC2 && console.byte(7) == 0x1E, "une MX29L1100");

    // Écrire la page 0x105 : remplir le tampon, puis donner le numéro.
    console.fill(128, 0x40);
    console.command(0xB4000000);
    console.store(save_chip, 128);
    console.command(0xA5000105);
    check(console.status() == 0x04, "écriture réussie");
    console.machine.bus().write<std::uint32_t>(save_chip, 0);
    console.finish();
    check(console.status() == 0, "réussite effacée");
    console.command(0xF0000000);
    // La puce compte en mots : la page 0x105 commence à l'adresse 0x105 * 64.
    console.load(save_chip + 0x105 * 64, 128);
    check(console.holds(128, 0x40), "page relue");
    check(console.machine.save_data().cartridge()[0x105 * 128 + 1] == 0x41, "à sa place dans la sauvegarde");

    // Une seconde écriture sans effacer ne peut que baisser des bits.
    std::fill_n(&console.byte(0), 128, std::uint8_t{0x0F});
    console.command(0xB4000000);
    console.store(save_chip, 128);
    console.command(0xA5000105);
    console.command(0xF0000000);
    console.load(save_chip + 0x105 * 64, 128);
    check(console.byte(0) == 0x00 && console.byte(0x1F) == 0x0F, "« et » bit à bit");

    // Effacer un secteur n'atteint que ses 128 pages.
    auto saved = console.machine.save_data().cartridge();
    saved[0xFF * 128] = 1;
    saved[0x180 * 128] = 2;
    console.command(0x4B000105);
    check(saved[0x105 * 128] == 0x00, "choisir n'efface pas encore");
    console.command(0x78000000);
    check(console.status() == 0x08, "effacement réussi");
    check(std::all_of(saved.begin() + 0x100 * 128, saved.begin() + 0x180 * 128, [](std::uint8_t byte) { return byte == 0xFF; }), "secteur effacé");
    check(saved[0xFF * 128] == 1 && saved[0x180 * 128] == 2, "ses voisins non");
    console.command(0x3C000000);
    console.command(0x78000000);
    check(std::ranges::all_of(saved, [](std::uint8_t byte) { return byte == 0xFF; }), "puce entière effacée");
}

void flash_ignores_writes_outside_its_page_buffer() {
    Console console{SaveType::flash};
    console.fill(128, 1);
    console.store(save_chip, 128);
    const auto empty = [&console] { return std::ranges::all_of(console.machine.save_data().cartridge(), [](std::uint8_t byte) { return byte == 0xFF; }); };
    check(empty(), "rien d'écrit sans commande");
    console.command(0xA5000000);
    check(console.machine.save_data().cartridge()[0] == 0, "la page écrite est celle du tampon, jamais rempli");
    console.command(0x4B000000);
    console.command(0x78000000);
    check(empty(), "effacée");
    console.command(0xA5000000);
    console.command(0x78000000);
    check(console.status() == 0x08 && !empty(), "effacer sans rien choisir n'efface rien");
    console.command(0x12345678);
    check(console.status() == 0x08, "commande inconnue sans effet");
}

void the_cartridge_says_which_chip_it_has() {
    const auto type_of = [](char first, char second, std::uint8_t setting = 0) {
        auto image = build_rom();
        image[0x3C] = static_cast<std::uint8_t>(first);
        image[0x3D] = static_cast<std::uint8_t>(second);
        image[0x3F] = setting;
        return declared_save_type(Rom{std::move(image)});
    };
    check(type_of('R', 'T') == SaveType::automatic, "jeu inconnu : on verra");
    check(type_of('Y', 'S') == SaveType::eeprom_16k, "jeu à grande EEPROM");
    check(type_of('E', 'P') == SaveType::eeprom_16k, "un jeu dont le code commence par E n'est pas un en-tête amateur");
    check(type_of('E', 'D', 0x00) == SaveType::none, "en-tête amateur : rien");
    check(type_of('E', 'D', 0x10) == SaveType::eeprom_4k && type_of('E', 'D', 0x21) == SaveType::eeprom_16k, "EEPROM");
    check(type_of('E', 'D', 0x30) == SaveType::sram && type_of('E', 'D', 0x40) == SaveType::sram && type_of('E', 'D', 0x60) == SaveType::sram, "SRAM");
    check(type_of('E', 'D', 0x50) == SaveType::flash, "FlashRAM");

    // Sans puce sur ce bus, il garde l'adresse qu'on vient d'y poser.
    Console console{SaveType::eeprom_4k};
    check(console.word(save_chip + 0x1234) == 0x12341236, "bus vide");
    console.fill(16, 1);
    console.store(save_chip, 16);
    check(console.machine.save_data().cartridge()[0] == 0xFF, "rien ne reçoit une écriture");
}

void a_new_console_finds_the_same_save() {
    const auto save = std::make_shared<SaveData>();
    {
        Console first{SaveType::automatic, save};
        first.fill(32, 0x20);
        first.store(save_chip + 0x100, 32);
    }
    Console second{SaveType::automatic, save};
    second.load(save_chip + 0x100, 32);
    check(second.holds(32, 0x20), "sauvegarde retrouvée après un redémarrage");
}

} // namespace

int main() {
    try {
        sram_keeps_what_is_copied_to_it();
        sram_banks_are_apart();
        flash_programs_and_erases();
        flash_ignores_writes_outside_its_page_buffer();
        the_cartridge_says_which_chip_it_has();
        a_new_console_finds_the_same_save();
    } catch (const std::exception& error) {
        std::cerr << "n64_save_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
