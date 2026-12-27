#include "check.hpp"
#include "joybus_host.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"
#include "test_rom.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <vector>

// Le Transfer Pak, du bus des manettes à une cartouche Game Boy.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::gbc::GamePak;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

// MBC5, 32 Kio de RAM à pile ; chaque octet de ROM dépend de sa banque.
std::shared_ptr<GamePak> make_game(std::uint8_t mark = 0) {
    std::vector<std::uint8_t> rom(8 * 0x4000);
    for (std::size_t i = 0; i < rom.size(); ++i) rom[i] = static_cast<std::uint8_t>(i + (i >> 14U) * 0x10U + mark);
    rom[0x147] = 0x1B;
    rom[0x149] = 0x03;
    return std::make_shared<GamePak>(std::move(rom));
}

struct Reader : JoybusHost {
    Reader() { chip.port(0).insert(Accessory::transfer_pak); }

    std::uint8_t get(std::uint32_t address) {
        const auto reply = read_pak(with_checksum(address));
        check(std::all_of(reply.bytes.begin(), reply.bytes.end() - 1, [&](std::uint8_t byte) { return byte == reply.bytes[0]; }), "un octet répété");
        return reply.bytes[0];
    }
    void set(std::uint32_t address, std::uint8_t value) { static_cast<void>(write_pak(with_checksum(address), Bytes(32, value))); }
    // Une écriture ou une lecture à une adresse de la Game Boy, par la fenêtre.
    void game_write(std::uint32_t address, std::uint8_t value) {
        set(0xA000, static_cast<std::uint8_t>(address >> 14U));
        set(0xC000 + (address & 0x3FFFU), value);
    }
    Bytes game_read(std::uint32_t address) {
        set(0xA000, static_cast<std::uint8_t>(address >> 14U));
        auto bytes = read_pak(with_checksum(0xC000 + (address & 0x3FFFU))).bytes;
        bytes.pop_back();
        return bytes;
    }
    void open() {
        set(0x8000, 0x84);
        set(0xB000, 1);
    }
};

void power_identifies_it() {
    Reader reader;
    check(reader.status() == 0x03, "un accessoire est là");
    reader.set(0x8000, 0xFE);
    check(reader.get(0x8000) == 0x00, "éteint");
    reader.set(0x8000, 0x84);
    check(reader.get(0x8000) == 0x84, "allumé, il rend la même valeur");
    reader.set(0x8000, 0x12);
    check(reader.get(0x8000) == 0x84, "une autre valeur ne l'éteint pas");
    check(reader.get(0xB000) == (0x80 | 0x40 | 0x08) && reader.get(0xB000) == (0x80 | 0x40), "aucune cartouche ; le redémarrage n'est dit qu'une fois");
    reader.set(0x8000, 0xFE);
    check(reader.get(0xB000) == 0x40, "éteint de nouveau");
    reader.set(0xB000, 1);
    reader.set(0x8000, 0x84);
    check((reader.get(0xB000) & 1U) == 0, "éteint, il n'écoute pas");
    reader.chip.port(0).insert(Accessory::none);
    reader.chip.port(0).insert(Accessory::transfer_pak);
    check(reader.get(0x8000) == 0x00, "rebranché, il repart éteint");
}

void the_window_shows_the_cartridge() {
    Reader reader;
    reader.chip.port(0).insert_game(make_game());
    check(reader.game_read(0x0100) == Bytes(32, 0), "éteint : rien");
    reader.set(0x8000, 0x84);
    check(reader.game_read(0x0100) == Bytes(32, 0), "fenêtre fermée : rien non plus");
    reader.set(0xB000, 1);
    check(reader.get(0xB000) == (0x80 | 0x01 | 0x08) && reader.get(0xB000) == (0x80 | 0x01), "prête");
    const auto header = reader.game_read(0x0140);
    check(header[7] == 0x1B && header[9] == 0x03 && header[0] == 0x40, "en-tête de la cartouche");
    check(reader.get(0xA000) == 0, "fenêtre sur le premier quart");
    check(reader.game_read(0x4000)[5] == 0x15, "banque 1");
    reader.game_write(0x2000, 6);
    check(reader.game_read(0x4000)[5] == 0x65 && reader.get(0xA000) == 1, "banque 6");
    check(reader.game_read(0xA000) == Bytes(32, 0xFF), "RAM fermée");
    reader.game_write(0x0000, 0x0A);
    static_cast<void>(reader.write_pak(with_checksum(0xE000), counting(32, 0x40)));
    reader.set(0xA000, 2);
    static_cast<void>(reader.write_pak(with_checksum(0xE000), counting(32, 0x40)));
    check(reader.game_read(0xA000) == counting(32, 0x40), "RAM de la cartouche");
    check(reader.game_read(0x8000) == Bytes(32, 0xFF) && reader.game_read(0xC000) == Bytes(32, 0xFF), "le reste du bus est vide");

    reader.set(0xB000, 0);
    check(reader.game_read(0xA000) == Bytes(32, 0), "fenêtre refermée");
    reader.game_write(0xA000, 0x99); // sans effet : la RAM est vérifiée plus bas
    reader.set(0xB000, 1);
    check(reader.game_read(0x4000)[5] == 0x15, "rouverte : la cartouche a redémarré");
    check(reader.game_read(0xA000) == Bytes(32, 0xFF), "sa RAM est refermée");
    reader.game_write(0x0000, 0x0A);
    check(reader.game_read(0xA000) == counting(32, 0x40), "mais gardée");
    reader.set(0xB000, 1);
    check(reader.game_read(0xA000) == counting(32, 0x40), "la rouvrir sans la fermer ne change rien");
    reader.set(0x8000, 0x84);
    check(reader.game_read(0xA000) == counting(32, 0x40), "allumer un lecteur allumé non plus");

    reader.chip.port(0).insert(Accessory::none);
    reader.chip.port(0).insert(Accessory::transfer_pak);
    reader.set(0x8000, 0x84);
    check(reader.game_read(0x4000) == Bytes(32, 0), "rebranché, sa fenêtre est fermée");
}

void bad_addresses_are_ignored() {
    Reader reader;
    reader.chip.port(0).insert_game(make_game());
    reader.open();
    static_cast<void>(reader.write_pak(with_checksum(0x8000) ^ 1U, Bytes(32, 0xFE)));
    check(reader.get(0x8000) == 0x84, "somme de contrôle fausse : rien ne change");
    check(reader.get(0x9000) == 0 && reader.get(0x0000) == 0, "adresses sans registre");
}

void states_need_the_same_cartridge() {
    const auto rom = std::make_shared<const Rom>(build_rom());
    const auto game = make_game();
    const auto fresh = [&](std::shared_ptr<GamePak> pak) {
        auto machine = std::make_unique<Machine>(rom);
        machine->insert_accessory(1, Accessory::transfer_pak);
        machine->insert_game_pak(1, std::move(pak));
        machine->run_field();
        return machine;
    };
    const auto machine = fresh(game);
    game->write(0x2000, 5);
    game->write(0x0000, 0x0A);
    game->write(0xA000, 0x99);
    const auto state = machine->save_state();
    game->write(0x2000, 2);
    game->write(0xA000, 0x11);
    fresh(game)->load_state(state);
    check(game->read(0x4005) == 0x55 && game->read(0xA000) == 0x99, "la cartouche Game Boy revient avec l'état");
    check(fresh(game)->save_state().size() == state.size(), "taille constante");
    expect_failure<ravenemu::SaveStateError>([&] { fresh(nullptr)->load_state(state); }, "sans elle, état refusé");
    expect_failure<ravenemu::SaveStateError>([&] { fresh(make_game(1))->load_state(state); }, "avec une autre aussi");
    const auto without = fresh(nullptr)->save_state();
    expect_failure<ravenemu::SaveStateError>([&] { fresh(game)->load_state(without); }, "et une cartouche en trop");
}

} // namespace

int main() {
    try {
        power_identifies_it();
        the_window_shows_the_cartridge();
        bad_addresses_are_ignored();
        states_need_the_same_cartridge();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Transfer Pak : tous les tests passent\n";
    return 0;
}
