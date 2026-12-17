#include "cartridge/game_card.hpp"
#include "infrared/cartridge_infrared_port.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

// Cartouches à infrarouge, d'après GBATEK (« DS Cart Infrared Cartridge SPI
// Commands », « DS Cartridge Protocol ») : la puce infrarouge prise seule, puis
// derrière le SPI de la cartouche, l'identifiant de puce et les états.
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t idle_loop = 0xeaff'fffeU;  // B .

// La puce seule, une Flash de 512 Kio derrière elle (celle des jeux Pokémon) :
// une commande par sélection.
void port_test() {
    SaveMemory save;
    save.set_type(SaveType::flash_512k);
    CartridgeInfraredPort port;
    const auto command = [&](std::initializer_list<std::uint8_t> bytes) {
        Bytes replies;
        for (const auto byte : bytes) replies.push_back(port.transfer(byte, save, 0));
        port.deselect(save);
        return replies;
    };
    check(command({0x08, 0x00, 0x00}) == Bytes{0x00, 0xaa, 0x00}, "08h : version AAh, puis des 00h");
    check(command({0x08, 0xff}) == Bytes{0x00, 0xaa}, "08h : la version à chaque commande");
    check(command({0x01, 0xff, 0xff}) == Bytes{0x00, 0x00, 0x00}, "01h : aucun paquet reçu, longueur 0");
    check(command({0x02, 0x06, 0x0a}) == Bytes{0x00, 0x00, 0x00}, "02h : émission, sans réponse");
    check(command({0x00, 0x05, 0x00}) == Bytes{0x00, 0xff, 0x00}, "00h : RDSR passe à la sauvegarde");
    command({0x00, 0x06});
    check(command({0x00, 0x05, 0x00})[2] == 0x02, "00h : WREN atteint la sauvegarde, puis RDSR");
    command({0x00, 0x0a, 0x01, 0x23, 0x45, 'P', 'K'});
    check(save.data()[0x12345] == 'P' && save.data()[0x12346] == 'K' && command({0x00, 0x05, 0x00})[2] == 0x00,
          "00h : PW écrit ; relâcher la puce finit l'écriture (WEL retombé)");
    check(command({0x00, 0x03, 0x01, 0x23, 0x45, 0x00, 0x00}) == Bytes{0x00, 0xff, 0xff, 0xff, 0xff, 'P', 'K'}, "00h : lecture");
    command({0x06});
    command({0x00, 0x0a, 0x01, 0x23, 0x45, 'X'});
    check(save.data()[0x12345] == 'P', "06h sans préfixe : WREN n'atteint pas la sauvegarde");
    command({0x00, 0x06});
    command({0x0a, 0x01, 0x23, 0x45, 'X'});
    check(save.data()[0x12345] == 'P' && command({0x00, 0x05, 0x00})[2] == 0x02, "PW sans préfixe : ignoré, WEL intact");
    port.transfer(0x00, save, 0);
    port.reset();
    check(command({0x08, 0x00}) == Bytes{0x00, 0xaa}, "reset : la puce attend une commande");
}

// Derrière le SPI de la cartouche, comme le SDK : le préfixe, puis la commande
// et l'adresse d'une instruction, les données d'une autre (détection du type
// de la sauvegarde, save_memory.hpp).
void card_test() {
    GameCard card;
    card.insert(Bytes(0x1000), 0xc2U | chip_id_infrared);
    check(card.has_infrared(), "identifiant à drapeau infrarouge : la puce est là");
    Scheduler scheduler;
    Cycles now = 0;
    const auto send = [&](std::uint8_t byte, bool hold, std::uint32_t instruction) {
        card.write(0x00, 0xa000U | (hold ? 0x40U : 0U), 0xffffU, now, scheduler);  // slot, SPI, 4 MHz
        card.write(0x00, std::uint32_t{byte} << 16U, 0x00ff'0000U, now, scheduler, instruction);
        now += 64;
        return static_cast<std::uint8_t>(card.read(0x00, now) >> 16U);
    };
    constexpr std::uint32_t prefix_instruction = 0x0380'0600U;
    constexpr std::uint32_t command_instruction = 0x0380'0670U;
    constexpr std::uint32_t data_instruction = 0x0380'06b4U;
    const auto command = [&](std::initializer_list<std::uint8_t> head, std::initializer_list<std::uint8_t> data) {
        std::vector<std::pair<std::uint8_t, std::uint32_t>> bytes{{0x00, prefix_instruction}};
        for (const auto byte : head) bytes.emplace_back(byte, command_instruction);
        for (const auto byte : data) bytes.emplace_back(byte, data_instruction);
        Bytes replies;
        for (std::size_t index = 0; index < bytes.size(); ++index)
            replies.push_back(send(bytes[index].first, index + 1 < bytes.size(), bytes[index].second));
        return replies;
    };
    command({0x03, 0x00, 0x01, 0x00}, {0x00});
    check(card.save().type() == SaveType::flash_1m, "lecture de 3 octets d'adresse : Flash, malgré le préfixe");
    command({0x06}, {});
    command({0x0a, 0x00, 0x01, 0x00}, {0x5a});
    check(card.save().type() == SaveType::flash_1m && card.save().data()[0x100] == 0x5a && card.save().dirty(),
          "PW : la Flash se confirme, écriture signalée à l'hôte");
    check(command({0x03, 0x00, 0x01, 0x00}, {0x00}).back() == 0x5a, "relue par AUXSPIDATA");
    send(0x00, true, prefix_instruction);
    send(0x03, true, command_instruction);
    card.write(0x00, 0xc000U, 0xffffU, now, scheduler);  // mode ROM
    send(0x08, true, command_instruction);
    check(send(0x00, false, data_instruction) == 0xaa, "quitter le mode SPI relâche la puce infrarouge : 08h est une commande");
    send(0x00, true, prefix_instruction);
    card.insert(Bytes(0x1000), 0xc2U | chip_id_infrared);
    send(0x08, true, command_instruction);
    check(send(0x00, false, data_instruction) == 0xaa, "cartouche insérée : la puce attend une commande");
    GameCard plain;
    plain.insert(Bytes(0x1000), 0xc2U);
    check(!plain.has_infrared(), "sans le drapeau : pas de puce infrarouge");
}

// Identifiant de puce : bit 0 du 3e octet pour un code de jeu en « I », recopié
// en RAM par le démarrage direct.
void chip_id_test() {
    const auto infrared = build_test_rom("IPKF", {idle_loop}, {idle_loop});
    const auto plain = build_test_rom("APKF", {idle_loop}, {idle_loop});
    check(cartridge_chip_id(parse_header(infrared)) == 0x0001'00c2U, "code en « I » : C2h, 00h, puis 01h, drapeau infrarouge");
    check(cartridge_chip_id(parse_header(infrared)) == (cartridge_chip_id(parse_header(plain)) | chip_id_infrared),
          "code en « I » : le drapeau, le reste inchangé");
    check((cartridge_chip_id(parse_header(plain)) & chip_id_infrared) == 0, "autre code : pas de drapeau");
    Machine machine{infrared};
    check(machine.hw.card.has_infrared() && main_word(machine, 0x027f'f800U) == machine.hw.card.chip_id() &&
              (main_word(machine, 0x027f'fc00U) & chip_id_infrared) != 0,
          "démarrage direct : l'identifiant à drapeau en RAM");
}

std::uint16_t state_version(const Bytes& bytes) { return static_cast<std::uint16_t>((bytes[4] << 8U) | bytes[5]); }

// Version 4 de l'état, pour les seules cartouches à infrarouge : prise au
// milieu d'une lecture par la puce, relue dans les deux dispositions. Un état
// d'avant la puce garde l'identifiant sans drapeau, donc la cartouche sans puce.
void state_test() {
    const auto rom = build_test_rom("IPKF", {idle_loop}, {idle_loop});
    const auto send = [](Machine& machine, std::uint8_t byte, bool hold) {
        auto& hw = machine.hw;
        hw.card.write(0x00, 0xa000U | (hold ? 0x40U : 0U), 0xffffU, hw.now, hw.scheduler);
        hw.card.write(0x00, std::uint32_t{byte} << 16U, 0x00ff'0000U, hw.now, hw.scheduler);
        return static_cast<std::uint8_t>(hw.card.read(0x00, hw.now) >> 16U);
    };
    Machine machine{rom};
    machine.hw.card.save().set_type(SaveType::flash_512k);
    for (const auto byte : {0x00, 0x06}) send(machine, static_cast<std::uint8_t>(byte), byte == 0x00);
    for (const auto byte : {0x00, 0x0a, 0x00, 0x00, 0x10}) send(machine, static_cast<std::uint8_t>(byte), true);
    send(machine, 'R', false);
    machine.run_frame();
    for (const auto byte : {0x00, 0x03, 0x00, 0x00, 0x10}) send(machine, static_cast<std::uint8_t>(byte), true);
    const auto state = machine.save_state();
    check(state_version(state) == 4, "cartouche à infrarouge : état de version 4");
    bool layouts = true;
    for (const unsigned index_bytes : {4U, 8U}) {
        Machine copy{rom};
        copy.load_state(machine.save_state(index_bytes));
        layouts = layouts && send(copy, 0x00, false) == 'R';
    }
    check(layouts, "version 4 relue dans les deux dispositions, au milieu de la lecture");
    Machine copy{rom};
    copy.load_state(state);
    check(copy.save_state() == state && send(copy, 0x00, false) == 'R' && send(machine, 0x00, false) == 'R' &&
              copy.save_state() == machine.save_state(),
          "relu : le même état, la même suite");
    // Sans les 3 octets de la puce, en version 3 : aucune version de RavenCore
    // n'écrit une version 3 avec le drapeau infrarouge.
    auto older = state;
    older.resize(older.size() - 3);
    older[5] = 3;
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(older); },
                                             "version 3 à drapeau infrarouge acceptée");
    // État d'avant la puce : l'identifiant de son démarrage, sans le drapeau.
    Machine legacy{rom};
    legacy.hw.card.insert(legacy.hw.card.shared_rom(), legacy.hw.card.chip_id() & ~chip_id_infrared);
    legacy.hw.card.save().set_type(SaveType::flash_512k);
    const auto legacy_state = legacy.save_state();
    Machine old{rom};
    old.load_state(legacy_state);
    send(old, 0x06, false);
    send(old, 0x05, true);
    check(state_version(legacy_state) == 1 && !old.hw.card.has_infrared() && send(old, 0x00, false) == 0x02,
          "état d'avant la puce : relu sans puce infrarouge, la sauvegarde répond directement");
    auto truncated = state;
    truncated.pop_back();
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(truncated); }, "version 4 tronquée acceptée");
    auto future = state;
    future[5] = 5;
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(future); }, "version 5 acceptée");
    Machine plain{build_test_rom("APKF", {idle_loop}, {idle_loop})};
    plain.run_frame();
    check(state_version(plain.save_state()) == 1, "autre cartouche : toujours la version 1");
}

} // namespace

int main() {
    port_test();
    card_test();
    chip_id_test();
    state_test();
    return 0;
}
