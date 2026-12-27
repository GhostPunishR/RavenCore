#include "check.hpp"
#include "cheats/gameshark.hpp"
#include "machine/machine.hpp"
#include "test_rom.hpp"

#include <exception>
#include <initializer_list>
#include <iostream>
#include <string>
#include <string_view>

// Les codes GameShark : leur écriture, leurs conditions, la répétition, et ceux
// qui s'appliquent avant la première instruction du jeu.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

void run(Rdram& memory, std::string_view code, bool button = false) {
    GameShark device;
    device.set(0, true, code);
    device.run(memory, button);
}

void lines_are_read() {
    const auto code = parse_gameshark("8033B21E 0008+D033AFA10020\r\n8133b176,ABCD;");
    check(code.size() == 3, "trois lignes, quels que soient leurs séparateurs");
    check(code[0].type == 0x80 && code[0].address == 0x33B21E && code[0].value == 8, "type, adresse et valeur");
    check(code[1].type == 0xD0 && code[1].address == 0x33AFA1 && code[1].value == 0x20, "douze chiffres d'un trait");
    check(code[2].type == 0x81 && code[2].value == 0xABCD, "minuscules acceptées");
}

void bad_codes_are_refused() {
    for (const char* text : {"", " + ", "8033B21E", "8033B21E 00", "8033B21 0008", "8033B21G 0008", "8033B21E 000Z", "8033B21E 0008 80",
                             "12345678 0000", "90000000 0000", "82000000 0000", "D4000000 0000", "D0000100 0000", "50000402 0000",
                             "50000402 0000 D0000100 0000 80000100 0001", "50000402 0000 F0000100 0001"})
        expect_failure<GameSharkError>([text] { static_cast<void>(parse_gameshark(text)); }, "code mal écrit refusé");
    std::string many;
    for (std::size_t i = 0; i <= gameshark_max_lines; ++i) many += "80000000 0000\n";
    expect_failure<GameSharkError>([&] { static_cast<void>(parse_gameshark(many)); }, "liste trop longue refusée");
    check(parse_gameshark("DE000400 0000 FF000000 0000 CC000000 0000 20000000 0000").size() == 4, "réglages de l'appareil acceptés");
}

void writes_have_their_width() {
    Rdram memory;
    memory.write<std::uint32_t>(0x100, 0x11223344);
    run(memory, "80000101 FFAA");
    check(memory.read<std::uint32_t>(0x100) == 0x11AA3344, "un octet, le bas de la valeur");
    run(memory, "81000102 5566");
    check(memory.read<std::uint32_t>(0x100) == 0x11AA5566, "deux octets");
    run(memory, "81000103 7788");
    check(memory.read<std::uint32_t>(0x100) == 0x11AA7788, "adresse impaire arrondie en dessous");
    run(memory, "A0000100 0001 A1000102 0203");
    check(memory.read<std::uint32_t>(0x100) == 0x01AA0203, "sans passer par le cache");
    run(memory, "DE000400 0000 FF000100 0000 CC000100 0000 20000100 0000 F1000100 0000 EE000000 0000");
    check(memory.read<std::uint32_t>(0x100) == 0x01AA0203 && memory.read<std::uint32_t>(0x318) == 0, "rien d'autre n'écrit pendant le jeu");

    Rdram small{Rdram::standard_size};
    run(small, "81400000 1234 80FFFFFF 0012");
    check(small.read<std::uint16_t>(0) == 0, "au-delà de la mémoire, rien");
}

void button_writes_wait_for_the_button() {
    Rdram memory;
    run(memory, "88000100 0011 89000102 2233");
    check(memory.read<std::uint32_t>(0x100) == 0, "bouton relâché");
    run(memory, "88000100 0011 89000102 2233", true);
    check(memory.read<std::uint32_t>(0x100) == 0x11002233, "bouton appuyé");
}

// Vrai si la condition laisse passer l'écriture qui la suit.
bool passes(Rdram& memory, const std::string& conditions, bool button = false) {
    memory.write<std::uint8_t>(0x200, 0);
    run(memory, conditions + " 80000200 0001 80000201 0001", button);
    check(memory.read<std::uint8_t>(0x201) == 1, "la ligne d'après s'exécute toujours");
    return memory.read<std::uint8_t>(0x200) == 1;
}

void conditions_guard_the_next_line() {
    Rdram memory;
    memory.write<std::uint16_t>(0x100, 0x1234);
    check(passes(memory, "D0000100 0012") && !passes(memory, "D0000100 0013"), "octet égal");
    check(passes(memory, "D0000101 FF34"), "seul le bas de la valeur compte");
    check(passes(memory, "D1000100 1234") && !passes(memory, "D1000100 0034"), "deux octets égaux");
    check(!passes(memory, "D2000100 0012") && passes(memory, "D2000100 0013"), "octet différent");
    check(!passes(memory, "D3000100 1234") && passes(memory, "D3000100 1235"), "deux octets différents");
    check(!passes(memory, "D8000100 0012") && passes(memory, "D8000100 0012", true) && !passes(memory, "D8000100 0013", true), "égal, avec le bouton");
    check(!passes(memory, "D9000100 1234") && passes(memory, "D9000100 1234", true), "le même sur deux octets");
    check(!passes(memory, "DA000100 0013") && passes(memory, "DA000100 0013", true) && !passes(memory, "DA000100 0012", true), "différent, avec le bouton");
    check(!passes(memory, "DB000100 1235") && passes(memory, "DB000100 1235", true), "le même sur deux octets");
    check(passes(memory, "D0000100 0012 D0000101 0034"), "deux conditions vraies");
    check(!passes(memory, "D0000100 0013 D0000101 0034") && !passes(memory, "D0000100 0012 D0000101 0035"), "une seule fausse suffit à bloquer");
}

void repeated_writes() {
    Rdram memory;
    run(memory, "50000304 0002 81000100 0010 80000120 00FF");
    check(memory.read<std::uint16_t>(0x100) == 0x10 && memory.read<std::uint16_t>(0x104) == 0x12 && memory.read<std::uint16_t>(0x108) == 0x14, "trois écritures");
    check(memory.read<std::uint16_t>(0x10C) == 0 && memory.read<std::uint16_t>(0x102) == 0, "et pas une de plus");
    check(memory.read<std::uint32_t>(0x120) == 0xFF000000, "la ligne d'après n'est pas répétée");
    run(memory, "50000301 FFFF 80000140 0005");
    check(memory.read<std::uint32_t>(0x140) == 0x05040300, "un pas négatif");
    run(memory, "50000001 0000 80000150 0005");
    check(memory.read<std::uint8_t>(0x150) == 0, "zéro fois");
    run(memory, "D0000140 0006 50000401 0000 80000160 0005 80000170 0001");
    check(memory.read<std::uint32_t>(0x160) == 0 && memory.read<std::uint8_t>(0x170) == 1, "condition fausse : ni répétition, ni écriture");
    run(memory, "D0000140 0005 50000401 0000 80000160 0005");
    check(memory.read<std::uint32_t>(0x160) == 0x05050505, "condition vraie : tout s'écrit");
    run(memory, "50001101 0000 80000200 0009 80000220 0001");
    check(memory.read<std::uint8_t>(0x210) == 9 && memory.read<std::uint8_t>(0x211) == 0 && memory.read<std::uint8_t>(0x221) == 0, "dix-sept fois, puis une");
    run(memory, "50000201 0000 88000180 0007");
    check(memory.read<std::uint16_t>(0x180) == 0, "un code à bouton se répète aussi");
    run(memory, "50000201 0000 88000180 0007", true);
    check(memory.read<std::uint16_t>(0x180) == 0x0707, "quand on appuie");
}

void codes_keep_their_place() {
    Rdram memory;
    GameShark device;
    device.set(5, true, "80000100 0005");
    device.set(2, true, "80000100 0002 80000101 0002");
    device.run(memory, false);
    check(memory.read<std::uint16_t>(0x100) == 0x0502, "dans l'ordre de leurs numéros");
    device.set(5, false, "80000100 0005");
    device.run(memory, false);
    check(memory.read<std::uint16_t>(0x100) == 0x0202, "un code éteint ne fait plus rien");
    expect_failure<GameSharkError>([&] { device.set(2, true, "mauvais"); }, "code refusé");
    memory.write<std::uint16_t>(0x100, 0);
    device.run(memory, false);
    check(memory.read<std::uint16_t>(0x100) == 0, "sa place reste vide");
    device.set(1, true, "80000100 0001");
    device.clear();
    device.run(memory, false);
    check(memory.read<std::uint16_t>(0x100) == 0, "liste vidée");
}

// Ce programme de démarrage copie un mot au point d'entrée, puis y saute ; ce
// mot est une instruction qui note la taille de la mémoire.
std::vector<std::uint32_t> loader() {
    using namespace mips;
    return {lui(1, 0xA000), lui(2, 0x8C22), ori(2, 2, 0x0318), sw(2, 1, 0x400), // LW r2, 0x318(r1)
            lui(2, 0xAC22), ori(2, 2, 0x0500), sw(2, 1, 0x404),                 // SW r2, 0x500(r1)
            lui(3, 0x8000), ori(3, 3, 0x0400), special(0x08, 0, 3, 0), nop};
}

void boot_codes_come_before_the_game() {
    GameShark device;
    check(!device.patches_boot(), "rien à faire au démarrage");
    device.set(0, true, "80000100 0001 81000404 0000");
    check(!device.patches_boot(), "ni avec des codes ordinaires");
    device.set(1, true, "EE000000 0000");
    check(device.patches_boot(), "retirer l'Expansion Pak se fait au démarrage");
    device.set(1, true, "F1000406 0600 F0000420 00AB");
    check(device.patches_boot(), "une écriture au démarrage aussi");
    device.set(2, true, "EE000000 0000");

    Machine machine{build_rom(loader())};
    check(machine.run_to_entry_point(), "le jeu est prêt");
    check(machine.cpu().program_counter() == 0xFFFFFFFF80000400ULL && machine.rdram().read<std::uint32_t>(0x404) == 0xAC220500, "à sa première instruction");
    device.patch_boot(machine.rdram());
    check(machine.rdram().read<std::uint8_t>(0x420) == 0xAB && machine.rdram().read<std::uint8_t>(0x100) == 0, "seules les écritures de démarrage ont lieu");
    machine.run_field();
    check(machine.rdram().read<std::uint32_t>(0x600) == Rdram::standard_size, "le jeu voit son code changé et 4 Mio de mémoire");

    Machine stuck{build_rom()};
    check(!stuck.run_to_entry_point(), "un démarrage qui ne finit pas s'arrête là");
}

} // namespace

int main() {
    try {
        lines_are_read();
        bad_codes_are_refused();
        writes_have_their_width();
        button_writes_wait_for_the_button();
        conditions_guard_the_next_line();
        repeated_writes();
        codes_keep_their_place();
        boot_codes_come_before_the_game();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Codes GameShark : tous les tests passent\n";
    return 0;
}
