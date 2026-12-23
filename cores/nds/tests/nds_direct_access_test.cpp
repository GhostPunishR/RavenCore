#include "machine/machine.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <array>
#include <cstdint>
#include <random>
#include <vector>

/**
 * Chemins directs du bus de l'ARM9 : un bloc de mots (LDM, STM) rend les
 * mêmes valeurs et coûte les mêmes cycles que les mêmes accès mot par mot ;
 * le bloc de code d'un CPU suit la carte mémoire que l'autre modifie.
 */
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;

constexpr std::uint32_t loop = 0xeafffffeU;  // b .

// CP15 : contrôle, base et taille de la DTCM, taille de l'ITCM.
void set_tcm(Machine& machine, std::uint32_t control, std::uint32_t dtcm, std::uint32_t itcm) {
    auto& bus = machine.bus9;
    bus.coprocessor_write({15, 0, 9, 1, 0}, dtcm);
    bus.coprocessor_write({15, 0, 9, 1, 1}, itcm);
    bus.coprocessor_write({15, 0, 1, 0, 0}, control);
}

// Un bloc accepté équivaut aux mêmes accès un par un. Rend vrai s'il l'a été.
bool same_block(Machine& blocks, Machine& words, std::uint32_t address, unsigned count, bool write, std::uint32_t seed) {
    const auto before = blocks.hw.arm9_cycles;
    auto block = write ? blocks.bus9.write_block(address, count) : blocks.bus9.read_block(address, count);
    if (!block) {
        check(blocks.hw.arm9_cycles == before, "bloc refusé : aucun cycle compté");
        for (unsigned index = 0; index < count; ++index) {  // les deux machines restent au même point
            for (auto* machine : {&blocks, &words}) {
                if (write) machine->bus9.write32(address + index * 4, seed + index);
                else machine->bus9.read32(address + index * 4);
            }
        }
        return false;
    }
    for (unsigned index = 0; index < count; ++index) {
        if (write) {
            block.write(seed + index);
            words.bus9.write32(address + index * 4, seed + index);
        } else {
            check(block.read() == words.bus9.read32(address + index * 4), "bloc lu : mêmes mots");
        }
    }
    check(blocks.hw.arm9_cycles == words.hw.arm9_cycles, "bloc : mêmes cycles que mot par mot");
    return true;
}

void blocks_test() {
    std::mt19937 random{5};
    const auto word = [&] { return static_cast<std::uint32_t>(random()); };
    const auto rom = build_test_rom("####", {loop}, {loop});
    Machine blocks{rom};
    Machine words{rom};
    // Contrôles : TCM actives ou non, en mode de chargement, cache de données ;
    // DTCM au milieu de la RAM principale ou ailleurs, ITCM courte ou longue.
    constexpr std::array<std::uint32_t, 5> controls{0x0005'0005U, 0x0005'0001U, 0x000f'0005U, 0x0001'0000U, 0x0000'0004U};
    constexpr std::array<std::uint32_t, 3> dtcms{0x0200'8000U | 10U, 0x027c'0000U | 10U, 0x0b00'0000U | 12U};
    constexpr std::array<std::uint32_t, 2> itcms{0x20U, 0x0cU};
    unsigned accepted = 0;
    for (unsigned round = 0; round < 4000; ++round) {
        if (round % 50 == 0) {
            const auto control = controls[word() % controls.size()];
            const auto dtcm = dtcms[word() % dtcms.size()];
            const auto itcm = itcms[word() % itcms.size()];
            for (auto* machine : {&blocks, &words}) set_tcm(*machine, control, dtcm, itcm);
        }
        // Autour des frontières : ITCM, DTCM, miroirs de la RAM principale, WRAM.
        constexpr std::array<std::uint32_t, 9> edges{0x0000'8000U, 0x0200'8000U, 0x0200'c000U, 0x0240'0000U, 0x027c'0000U,
                                                     0x0300'0000U, 0x0b00'4000U, 0x0b00'8000U, 0x0200'0000U};
        const auto address = edges[word() % edges.size()] - 0x40U + (word() & 0x7cU);
        if (same_block(blocks, words, address, 1 + word() % 16, (word() & 1U) != 0, word())) ++accepted;
        // Un accès simple entre deux blocs : l'état séquentiel est le même.
        if (round % 3 == 0)
            for (auto* machine : {&blocks, &words}) machine->bus9.read32(address + 0x40U);
        check(blocks.hw.arm9_cycles == words.hw.arm9_cycles, "après le bloc : même suite séquentielle");
    }
    check(accepted > 1500, "la plupart des blocs sont directs");
    check(blocks.save_state() == words.save_state(), "mêmes mémoires et même état du bus");
}

// L'ARM7 boucle dans la WRAM partagée ; l'ARM9 change WRAMCNT, et l'ARM7 lit
// alors l'autre moitié, où la boucle écrit une autre valeur.
void moved_wram_test() {
    Machine machine{build_test_rom("####", {loop}, {loop})};
    auto& memory = machine.hw.memory;
    auto& bus = machine.bus9;
    constexpr std::uint32_t result = 0x0230'0000U;
    for (const auto half : {0U, 1U}) {
        const auto at = half * 0x4000U;
        const auto put = [&](std::uint32_t offset, std::uint32_t code) { store<4>(&memory.shared_wram[at + offset], code); };
        put(0, 0xe3a0'0001U + half);  // début: mov r0, #1 ou #2
        put(4, 0xe581'0000U);         //        str r0, [r1]
        put(8, 0xeaff'fffcU);         //        b début
    }
    machine.arm7.regs.r[1] = result;
    bus.write8(0x0400'0247U, 1);  // ARM7 : première moitié
    machine.arm7.jump(0x0300'0000U, false);
    machine.run_for(1000);
    check(load<4>(memory.main(result)) == 1, "l'ARM7 tourne dans sa moitié");
    bus.write8(0x0400'0247U, 2);  // ARM7 : seconde moitié
    machine.run_for(1000);
    check(load<4>(memory.main(result)) == 2, "WRAMCNT changé : l'ARM7 lit son nouveau code");
}

} // namespace

int main() {
    blocks_test();
    moved_wram_test();
    return 0;
}
