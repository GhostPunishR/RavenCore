#include "cheats/action_replay.hpp"
#include "machine/machine.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <cstdint>
#include <cstring>
#include <initializer_list>

/**
 * Codes Action Replay DS sur une machine démarrée : la mémoire que voit l'ARM7,
 * et la veille. Les types de code ont leurs tests dans la partie commune.
 */
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::ActionReplayError;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

// La liste des codes du frontend, sur une machine : RAM principale et WRAM
// de l'ARM7, sans les E/S ; chaque code a ses registres ; rien en veille.
void machine_test() {
    Machine machine{build_test_rom("RCHT", {0xeafffffeU}, {0xeafffffeU})};
    machine.run_frame();
    ActionReplay cheats;
    check(cheats.empty(), "aucun code");
    cheats.set(0, true, "02100000 11223344");
    cheats.set(3, true, "02500013 55667788 13800002 0000ABCD");  // miroir de la RAM, mot non aligné, WRAM
    cheats.set(4, true, "04000208 00000001");                    // IME de l'ARM7 : une E/S
    cheats.set(5, true, "D3000000 02000000");
    cheats.set(6, true, "00100004 00000009");                    // sans l'offset du code 6
    cheats.set(7, true, "023FFFFE 0000BEEF");                    // dernier mot de la RAM
    check(!cheats.empty(), "des codes");
    cheats.run(machine);
    check(main_word(machine, 0x0210'0000U) == 0x1122'3344U, "RAM principale");
    check(main_word(machine, 0x0210'0010U) == 0x5566'7788U, "miroir de la RAM, adresse alignée en dessous");
    check(machine.bus7.peek(0x0380'0000U, 4) == 0xabcd'0000U, "WRAM de l'ARM7, demi-mot du haut");
    check(!machine.hw.irq7.master(), "les E/S ne sont pas écrites");
    check(main_word(machine, 0x0210'0004U) == 0, "les codes ne partagent pas leurs registres");
    check(main_word(machine, 0x023f'fffcU) == 0xbeefU, "dernier mot de la RAM, adresse alignée en dessous");

    cheats.set(0, false, "02100000 11223344");
    std::memset(machine.main_ram().data() + 0x10'0000, 0, 4);
    expect_failure<ActionReplayError>([&] { cheats.set(3, true, "C4000000 00000000"); }, "code refusé");
    std::memset(machine.main_ram().data() + 0x10'0010, 0, 4);
    cheats.run(machine);
    check(main_word(machine, 0x0210'0000U) == 0 && main_word(machine, 0x0210'0010U) == 0,
          "un code désactivé ou refusé laisse sa place vide");
    expect_failure<ActionReplayError>([&] { cheats.set(ActionReplay::max_codes, true, "02000000 00000000"); },
                                      "trop de codes");
    cheats.clear();
    check(cheats.empty(), "liste vidée");
}

// IE : couvercle (IRQ 22) ; SWI Sleep.
const std::initializer_list<std::uint32_t> arm7_sleep{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03501U,  // mov r3, #0x400000
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xef070000U,  // swi #0x070000              ; Sleep
    0xeafffffeU,  // b .
};

void sleep_test() {
    Machine machine{build_test_rom("RCHS", {0xeafffffeU}, arm7_sleep)};
    machine.run_frame();
    check(machine.asleep(), "console en veille");
    ActionReplay cheats;
    cheats.set(0, true, "02100000 11223344");
    cheats.run(machine);
    check(main_word(machine, 0x0210'0000U) == 0, "en veille, l'ARM7 qui porte l'appareil est arrêté");
}

} // namespace

int main() {
    machine_test();
    sleep_test();
    return 0;
}
