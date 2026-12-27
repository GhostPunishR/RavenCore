#include "check.hpp"
#include "ravenemu/core.hpp"

#include <ravenemu/gbc/game_pak.hpp>

#include <cstdint>
#include <exception>
#include <iostream>
#include <utility>
#include <vector>

// Une cartouche Game Boy sans console : son bus, sa sauvegarde, ses états.
namespace {

using ravenemu::gbc::GamePak;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

// Chaque banque de 16 Kio commence par son numéro.
std::vector<std::uint8_t> make_rom(std::uint8_t type, std::uint8_t ram, std::size_t banks = 8) {
    std::vector<std::uint8_t> rom(banks * 0x4000);
    for (std::size_t bank = 0; bank < banks; ++bank) rom[bank * 0x4000] = static_cast<std::uint8_t>(bank);
    rom[0x147] = type;
    rom[0x149] = ram;
    return rom;
}

void banks_are_switched() {
    GamePak pak{make_rom(0x1B, 0x03)}; // MBC5, 32 Kio de RAM, pile
    check(pak.read(0x0000) == 0 && pak.read(0x4000) == 1, "banques de départ");
    pak.write(0x2000, 5);
    check(pak.read(0x4000) == 5, "banque choisie");
    check(pak.read(0x8000) == 0xFF && pak.read(0xC000) == 0xFF && pak.read(0xFFFF) == 0xFF, "le reste du bus n'est pas à elle");
    check(pak.read(0xA000) == 0xFF, "RAM fermée");
    pak.write(0x0000, 0x0A);
    pak.write(0x4000, 2);
    pak.write(0xA123, 0x5A);
    pak.write(0xC123, 0x77);
    check(pak.read(0xA123) == 0x5A, "RAM ouverte");
    pak.write(0x4000, 0);
    check(pak.read(0xA123) != 0x5A, "chaque banque a la sienne");
    expect_failure<ravenemu::RomLoadError>([] { GamePak refused{std::vector<std::uint8_t>(100)}; }, "image trop courte refusée");
    expect_failure<ravenemu::RomLoadError>([] { GamePak refused{make_rom(0xFD, 0)}; }, "cartouche inconnue refusée");
}

void battery_survives_a_reset() {
    GamePak pak{make_rom(0x1B, 0x03)};
    check(!pak.take_battery_change(), "rien d'écrit");
    pak.write(0x0000, 0x0A);
    pak.write(0x4000, 1);
    pak.write(0xA000, 0x12);
    pak.write(0x2000, 7);
    pak.reset();
    check(pak.read(0x4000) == 1 && pak.read(0xA000) == 0xFF, "banques de départ, RAM refermée");
    pak.write(0x0000, 0x0A);
    pak.write(0x4000, 1);
    check(pak.read(0xA000) == 0x12, "sauvegarde gardée");
    check(pak.take_battery_change() && !pak.take_battery_change(), "l'écriture d'avant est encore à enregistrer, une fois");
    const auto saved = pak.battery();
    check(saved && saved->size() == 0x8000 && (*saved)[0x2000] == 0x12, "fichier de sauvegarde");
    GamePak other{make_rom(0x1B, 0x03)};
    other.set_battery(*saved);
    check(!other.take_battery_change(), "reprendre un fichier n'est pas une écriture");
    other.write(0x0000, 0x0A);
    other.write(0x4000, 1);
    check(other.read(0xA000) == 0x12, "repris");
    GamePak plain{make_rom(0x19, 0)};
    check(!plain.battery() && !plain.take_battery_change(), "sans pile, pas de sauvegarde");
    plain.reset();
    check(plain.read(0x4000) == 1, "et un redémarrage simple");
}

void clock_follows_the_host() {
    std::int64_t now = 1'000'000;
    GamePak pak{make_rom(0x10, 0x03), [&now] { return now; }}; // MBC3 à horloge
    const auto seconds = [&pak] {
        pak.write(0x6000, 0);
        pak.write(0x6000, 1);
        pak.write(0x4000, 0x08);
        return pak.read(0xA000);
    };
    pak.write(0x0000, 0x0A);
    check(seconds() == 0, "horloge à zéro");
    now += 42;
    check(seconds() == 42, "42 secondes plus tard");
    pak.reset();
    now += 3;
    pak.write(0x0000, 0x0A);
    check(seconds() == 45, "elle continue");
}

void states_are_checked() {
    GamePak pak{make_rom(0x1B, 0x02)};
    pak.write(0x2000, 3);
    pak.write(0x0000, 0x0A);
    pak.write(0xA000, 0x34);
    const auto state = pak.save_state();
    pak.write(0x2000, 6);
    pak.write(0xA000, 0x56);
    static_cast<void>(pak.take_battery_change());
    pak.load_state(state);
    check(pak.read(0x4000) == 3 && pak.read(0xA000) == 0x34, "état relu");
    check(pak.take_battery_change(), "la sauvegarde qu'il ramène est à enregistrer");
    pak.write(0x2000, 4);
    auto damaged = state;
    damaged.pop_back();
    expect_failure<std::exception>([&] { pak.load_state(damaged); }, "état tronqué refusé");
    damaged = state;
    damaged.push_back(0);
    expect_failure<ravenemu::SaveStateError>([&] { pak.load_state(damaged); }, "état trop long refusé");
    check(pak.read(0x4000) == 4 && pak.read(0xA000) == 0x34, "la cartouche n'a pas bougé");
    check(pak.rom_hash() == GamePak{make_rom(0x1B, 0x02)}.rom_hash() && pak.rom_hash() != GamePak{make_rom(0x1B, 0x03)}.rom_hash(), "empreinte de la ROM");
}

} // namespace

int main() {
    try {
        banks_are_switched();
        battery_survives_a_reset();
        clock_follows_the_host();
        states_are_checked();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Cartouche Game Boy seule : tous les tests passent\n";
    return 0;
}
