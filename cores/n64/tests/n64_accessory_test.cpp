#include "check.hpp"
#include "serial/peripheral_chip.hpp"
#include "support/big_endian.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <numeric>
#include <vector>

// Le bus des manettes : identification, Controller Pak, Rumble Pak, et l'EEPROM
// de la cartouche au bout du cinquième canal.
namespace {

using namespace ravenemu::n64;
using ravenemu::testing::check;

using Bytes = std::vector<std::uint8_t>;

struct Reply {
    std::uint8_t error = 0; // les deux bits hauts de la longueur attendue
    Bytes bytes;
};

// La PIF seule, avec une manette dans la première prise.
struct Bus {
    explicit Bus(Eeprom::Size eeprom = Eeprom::Size::kbit4) : chip{*save, eeprom, wall_clock, false} { chip.port(0).set_controller({.connected = true}); }

    std::unique_ptr<SaveData> save = std::make_unique<SaveData>();
    Scheduler scheduler;
    WallClock wall_clock{scheduler};
    PeripheralChip chip;

    // Pose un échange sur un canal, le fait faire, et rend la réponse.
    Reply send(std::size_t channel, const Bytes& sent, std::size_t expected) {
        auto ram = chip.ram();
        std::ranges::fill(ram, std::uint8_t{0});
        std::size_t at = channel; // un zéro saute un canal
        ram[at++] = static_cast<std::uint8_t>(sent.size());
        ram[at++] = static_cast<std::uint8_t>(expected);
        std::ranges::copy(sent, ram.begin() + static_cast<std::ptrdiff_t>(at));
        at += sent.size();
        const std::size_t answer = at;
        ram[at + expected] = 0xFE;
        ram[63] = 1;
        chip.written();
        chip.before_read();
        Reply reply;
        reply.error = ram[channel + 1] & 0xC0U;
        reply.bytes.assign(ram.begin() + static_cast<std::ptrdiff_t>(answer), ram.begin() + static_cast<std::ptrdiff_t>(answer + expected));
        return reply;
    }
    std::uint8_t status() { return send(0, {0x00}, 3).bytes[2]; }
    // `address` porte déjà sa somme de contrôle.
    Reply read_pak(std::uint32_t address) { return send(0, {0x02, static_cast<std::uint8_t>(address >> 8U), static_cast<std::uint8_t>(address)}, 33); }
    Reply write_pak(std::uint32_t address, const Bytes& data) {
        Bytes sent{0x03, static_cast<std::uint8_t>(address >> 8U), static_cast<std::uint8_t>(address)};
        sent.insert(sent.end(), data.begin(), data.end());
        return send(0, sent, 1);
    }
};

Bytes counting(std::size_t count, std::uint8_t first = 0) {
    Bytes bytes(count);
    std::iota(bytes.begin(), bytes.end(), first);
    return bytes;
}

void eeprom_answers_on_the_fifth_channel() {
    Bus bus;
    check(bus.send(4, {0x00}, 3).bytes == Bytes{0x00, 0x80, 0x00}, "4 Kbit");
    check(bus.send(4, {0x04, 0x05}, 8).bytes == Bytes(8, 0xFF), "bloc vierge");
    Bytes write{0x05, 0x05};
    const auto data = counting(8, 0x30);
    write.insert(write.end(), data.begin(), data.end());
    check(bus.send(4, write, 1).bytes == Bytes{0x00}, "écriture acceptée");
    check(bus.send(4, {0x04, 0x05}, 8).bytes == data, "bloc relu");
    check(std::equal(data.begin(), data.end(), bus.save->eeprom().begin() + 40), "à sa place dans la sauvegarde");
    check(bus.send(4, {0x01}, 4).error == 0x80, "elle ne connaît pas les boutons");
    check(bus.send(4, {0x04}, 8).error == 0x80, "commande sans numéro de bloc");

    Bus large{Eeprom::Size::kbit16};
    check(large.send(4, {0xFF}, 3).bytes == Bytes{0x00, 0xC0, 0x00}, "16 Kbit");
    write[1] = 0xFF;
    static_cast<void>(large.send(4, write, 1));
    check(large.save->eeprom().back() == 0x37, "dernier bloc");

    Bus none{Eeprom::Size::absent};
    check(none.send(4, {0x00}, 3).error == 0x80, "pas de puce, pas de réponse");
    check(bus.send(5, {0x00}, 3).error == 0x80, "personne au bout du sixième canal");
}

void controllers_say_what_is_plugged_in() {
    Bus bus;
    check(bus.send(0, {0x00}, 3).bytes == Bytes{0x05, 0x00, 0x02}, "une manette, sans accessoire");
    check(bus.send(1, {0x00}, 3).error == 0x80, "prise vide");
    bus.chip.port(0).insert(Accessory::controller_pak);
    check(bus.status() == 0x03, "un accessoire vient d'arriver");
    check(bus.status() == 0x01, "puis il est là");
    bus.chip.port(0).insert(Accessory::controller_pak);
    check(bus.status() == 0x01, "le même : rien de neuf");
    bus.chip.port(0).insert(Accessory::none);
    check(bus.status() == 0x02, "retiré");
    const auto shorter = bus.send(0, {0x00}, 2);
    check(shorter.error == 0x40 && shorter.bytes == Bytes{0x05, 0x00}, "réponse plus longue que prévu : signalée");
    check(bus.chip.ram()[5] == 0xFE, "et coupée");
}

void controller_pak_blocks_are_checked() {
    Bus bus;
    bus.chip.port(0).insert(Accessory::controller_pak);
    // 0x0407 : l'adresse 0x0400 et sa somme de contrôle.
    const auto written = bus.write_pak(0x0407, counting(32));
    const auto sum = written.bytes[0];
    check(sum == 0x33, "reste de la division par x^8 + x^7 + x^2 + 1, faite à part");
    check(bus.status() == 0x03, "adresse acceptée");
    const auto read = bus.read_pak(0x0407);
    check(Bytes(read.bytes.begin(), read.bytes.end() - 1) == counting(32), "bloc relu");
    check(read.bytes.back() == sum, "même somme de contrôle à l'aller et au retour");
    check(bus.save->pak(0)[0x401] == 1, "à sa place dans la sauvegarde");

    static_cast<void>(bus.write_pak(0x0400, counting(32, 0x80)));
    check((bus.status() & 0x04U) != 0, "somme d'adresse fausse : signalée");
    check((bus.status() & 0x04U) == 0, "une seule fois");
    check(bus.save->pak(0)[0x401] == 1, "et rien d'écrit");

    // Sans accessoire, la somme revient inversée.
    bus.chip.port(0).insert(Accessory::none);
    const auto absent = bus.write_pak(0x0407, counting(32));
    check(absent.bytes[0] == static_cast<std::uint8_t>(~sum), "personne : somme inversée");
    check(bus.read_pak(0x0407).bytes.back() == 0xFF, "rien à lire non plus");
}

void rumble_pak_turns_its_motor() {
    Bus bus;
    bus.chip.port(0).insert(Accessory::rumble_pak);
    const auto identity = bus.read_pak(0x8001);
    check(std::all_of(identity.bytes.begin(), identity.bytes.end() - 1, [](std::uint8_t byte) { return byte == 0x80; }), "reconnaissable");
    static_cast<void>(bus.write_pak(0x8001, Bytes(32, 0x01)));
    check(!bus.chip.port(0).rumbling(), "le moteur n'est pas à cette adresse");
    static_cast<void>(bus.write_pak(0xC01B, Bytes(32, 0x01)));
    check(bus.chip.port(0).rumbling(), "moteur lancé");
    static_cast<void>(bus.write_pak(0xC01B, Bytes(32, 0x00)));
    check(!bus.chip.port(0).rumbling(), "moteur arrêté");
    static_cast<void>(bus.write_pak(0xC01B, Bytes(32, 0x01)));
    bus.chip.port(0).insert(Accessory::controller_pak);
    check(!bus.chip.port(0).rumbling(), "retiré, il ne tourne plus");
    check(bus.save->pak(0)[0] == 0 && bus.save->pak(0)[0x4000] == 0, "et n'a rien écrit dans le Controller Pak");
}

void new_controller_paks_are_formatted() {
    SaveData save;
    for (std::size_t port = 0; port < SaveData::pak_count; ++port) {
        const auto pak = save.pak(port);
        for (const std::size_t copy : {0x20U, 0x60U, 0x80U, 0xC0U}) {
            std::uint16_t sum = 0;
            for (std::size_t i = 0; i < 28; i += 2) sum = static_cast<std::uint16_t>(sum + load_big_endian<std::uint16_t>(&pak[copy + i]));
            check(load_big_endian<std::uint16_t>(&pak[copy + 28]) == sum, "somme de l'identité");
            check(load_big_endian<std::uint16_t>(&pak[copy + 30]) == static_cast<std::uint16_t>(0xFFF2 - sum), "et son complément");
        }
        unsigned sum = 0;
        for (std::size_t page = 5; page < 128; ++page) {
            check(load_big_endian<std::uint16_t>(&pak[0x100 + page * 2]) == 3, "page libre");
            sum += 3;
        }
        check(pak[0x101] == static_cast<std::uint8_t>(sum), "somme de la table");
        check(std::equal(pak.begin() + 0x100, pak.begin() + 0x200, pak.begin() + 0x200), "copie de la table");
        check(std::all_of(pak.begin() + 0x300, pak.end(), [](std::uint8_t byte) { return byte == 0; }), "aucune sauvegarde");
    }
    check(!std::ranges::equal(save.pak(0), save.pak(1)), "chacun a son numéro de série");
}

} // namespace

int main() {
    try {
        eeprom_answers_on_the_fifth_channel();
        controllers_say_what_is_plugged_in();
        controller_pak_blocks_are_checked();
        rumble_pak_turns_its_motor();
        new_controller_paks_are_formatted();
    } catch (const std::exception& error) {
        std::cerr << "n64_accessory_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
