#include "machine/machine.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>

/**
 * Instant des IRQ dans la machine : une IRQ devenue possible au milieu d'une
 * tranche de temps part avant l'instruction suivante, sur l'ARM9 comme sur
 * l'ARM7. Le même programme sur les deux CPU, assemblé par llvm-mc, source en
 * commentaire : R4 compte les instructions du programme principal, et chaque
 * entrée du gestionnaire le range. L'IRQ est celle de la FIFO IPC d'envoi
 * vide (IRQ 17), levée en la permettant dans IPCFIFOCNT.
 */
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

const std::initializer_list<std::uint32_t> program{
    // r0 : adresse du gestionnaire d'IRQ ; r8 : résultats
    0xe28f1068U,  // adr r1, .Lirq
    0xe5801000U,  // str r1, [r0]
    0xe3a02301U,  // mov r2, #0x04000000
    0xe282ad06U,  // add r10, r2, #0x180
    0xe3a09004U,  // mov r9, #4
    0xe3a07000U,  // mov r7, #0
    0xe3a04000U,  // mov r4, #0
    0xe3a03802U,  // mov r3, #0x20000
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE : FIFO d'envoi vide
    0xe1ca90b4U,  // strh r9, [r10, #4]         ; IPCFIFOCNT : IF levé, IME à 0
    0xe3a03001U,  // mov r3, #1
    0xe5823208U,  // str r3, [r2, #0x208]       ; IME : première IRQ
    0xe2844001U,  // add r4, r4, #1
    0xe2844001U,  // add r4, r4, #1
    0xe10f5000U,  // mrs r5, cpsr
    0xe3856080U,  // orr r6, r5, #0x80
    0xe121f006U,  // msr cpsr_c, r6             ; IRQ masquées
    0xe1ca70b4U,  // strh r7, [r10, #4]
    0xe1ca90b4U,  // strh r9, [r10, #4]         ; IF levé
    0xe2844001U,  // add r4, r4, #1
    0xe121f005U,  // msr cpsr_c, r5             ; deuxième IRQ
    0xe2844001U,  // add r4, r4, #1
    0xe1ca70b4U,  // strh r7, [r10, #4]
    0xe3a07001U,  // mov r7, #1                 ; un acquittement sauté
    0xe1ca90b4U,  // strh r9, [r10, #4]         ; troisième IRQ, puis la même au retour
    0xe2844001U,  // add r4, r4, #1
    0xe5884000U,  // str r4, [r8]
    0xeafffffeU,  // b .
    // .Lirq:
    0xe4884004U,  // str r4, [r8], #4
    0xe2577001U,  // subs r7, r7, #1
    0x012fff1eU,  // bxeq lr
    0xe3a07000U,  // mov r7, #0
    0xe3a00301U,  // mov r0, #0x04000000
    0xe3a01802U,  // mov r1, #0x20000
    0xe5801214U,  // str r1, [r0, #0x214]       ; acquitte IF
    0xe12fff1eU,  // bx lr
};

void next_instruction_test() {
    constexpr std::array<std::uint32_t, 2> results{0x0220'0000U, 0x0220'0100U};  // ARM9, ARM7
    Machine machine{build_test_rom("RVNT", program, program)};
    machine.arm9.regs.r[0] = 0x027c'3ffcU;  // DTCM + 0x3FFC
    machine.arm9.regs.r[8] = results[0];
    machine.arm7.regs.r[0] = 0x0380'fffcU;
    machine.arm7.regs.r[8] = results[1];
    machine.run_frame();
    for (const auto at : results) {
        check(main_word(machine, at) == 0, "IME permis, IF déjà levé : IRQ avant l'instruction suivante");
        check(main_word(machine, at + 4) == 3, "CPSR écrit par MSR : l'IRQ en attente part aussitôt");
        check(main_word(machine, at + 8) == 4, "IF levé en cours de tranche : IRQ avant l'instruction suivante");
        check(main_word(machine, at + 12) == 4, "IRQ non acquittée : reprise au retour, avant toute instruction");
        check(main_word(machine, at + 16) == 5, "programme repris là où il était");
    }
}

} // namespace

int main() {
    next_instruction_test();
    return 0;
}
