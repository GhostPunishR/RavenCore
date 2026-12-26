#include "check.hpp"
#include "signal_program.hpp"

#include <exception>
#include <iostream>

// Unité scalaire du RSP, ses registres et son avance à côté du processeur.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

constexpr std::uint32_t status = 0x04040010;
constexpr std::uint32_t halted = 0x1;
constexpr std::uint32_t broke = 0x2;

void arithmetic_never_traps() {
    SignalBench bench;
    bench.unit.set_reg(1, 0x7FFFFFFF);
    bench.unit.set_reg(2, 0x80000000);
    bench.run({mips::special(0x20, 3, 1, 1), mips::immediate(0x08, 4, 1, 1), mips::special(0x22, 5, 2, 1), mips::special(0x2A, 6, 2, 1),
               mips::special(0x2B, 7, 2, 1), mips::special(0x03, 8, 0, 2, 31), mips::special(0x06, 9, 1, 2), mips::special(0x27, 10, 1, 2),
               mips::immediate(0x0B, 11, 1, -1), mips::special(0x20, 0, 1, 1)});
    const auto& unit = bench.unit;
    check(unit.reg(3) == 0xFFFFFFFE && unit.reg(4) == 0x80000000 && unit.reg(5) == 1, "ADD, ADDI et SUB débordent sans exception");
    check(unit.reg(6) == 1 && unit.reg(7) == 0 && unit.reg(11) == 1, "comparaisons avec et sans signe");
    check(unit.reg(8) == 0xFFFFFFFF && unit.reg(9) == 1 && unit.reg(10) == 0, "décalages, dont le compte sur 5 bits, et NOR");
    check(unit.reg(0) == 0, "le registre zéro reste nul");
}

void memory_needs_no_alignment() {
    SignalBench bench;
    bench.number_data();
    bench.unit.set_reg(1, 0xFFFFF000U + 0xFFD); // seuls 12 bits de l'adresse comptent
    bench.run({mips::lw(2, 1, 0), mips::immediate(0x21, 3, 1, 2), mips::immediate(0x25, 4, 1, 1), mips::immediate(0x20, 5, 1, 0),
               mips::immediate(0x27, 6, 0, 1), mips::sw(2, 0, 0x101), mips::immediate(0x29, 2, 1, 2)});
    check(bench.unit.reg(2) == 0xFDFEFF00, "un mot à cheval sur la fin de la DMEM reprend au début");
    check(bench.unit.reg(3) == 0xFFFFFF00 && bench.unit.reg(4) == 0xFEFF, "demi-mots, avec et sans signe");
    check(bench.unit.reg(5) == 0xFFFFFFFD, "octet signé");
    check(bench.unit.reg(6) == 0x01020304, "LWU vaut LW, et n'a pas besoin d'alignement");
    check(bench.data(0x100) == 0x00FDFEFF && bench.data(0x104) == 0x00050607, "écriture mal alignée");
    check(bench.data(0xFFC) == 0xFCFDFEFF && bench.data(0) == 0x00010203, "SH : octet haut en fin de mémoire, octet bas au début");
}

void branches_keep_their_delay_slot() {
    SignalBench bench;
    bench.unit.set_reg(2, 0xFFFFFFFF);
    bench.run({mips::beq(0, 0, 2), mips::addiu(3, 3, 1), mips::addiu(3, 3, 16), mips::immediate(0x01, 0x10, 2, 2), // BLTZAL
               mips::addiu(4, 31, 0), mips::addiu(3, 3, 16), mips::immediate(0x01, 0x11, 2, 2),                     // BGEZAL non pris
               mips::addiu(5, 31, 0), mips::addiu(3, 3, 1)});
    check(bench.unit.reg(3) == 2, "l'instruction qui suit un saut s'exécute, les suivantes non");
    check(bench.unit.reg(4) == 0x14 && bench.unit.reg(5) == 0x20, "le retour est noté avant elle, même sans saut");

    SignalBench jumps;
    jumps.unit.set_reg(7, 0xABCDE013); // JALR ne garde que l'adresse d'un mot de l'IMEM
    jumps.run({mips::special(0x09, 31, 7, 0), mips::addiu(7, 0, 0), mips::addiu(3, 3, 16), mips::addiu(3, 3, 16), mips::addiu(3, 3, 1)});
    check(jumps.unit.reg(3) == 1 && jumps.unit.reg(31) == 8, "JALR lit son adresse avant l'instruction suivante");

    SignalBench around;
    around.set_data(0x1FFC, mips::addiu(3, 3, 1));
    around.set_data(0x1000, mips::addiu(3, 3, 2));
    around.set_data(0x1004, mips::halt);
    around.start(0xFFC);
    around.unit.run(10);
    check(around.unit.reg(3) == 3, "après la fin de l'IMEM vient son début");
}

void break_stops_the_program() {
    SignalBench bench;
    bench.run({mips::beq(0, 0, 3), mips::halt, mips::nop, mips::nop, mips::addiu(3, 0, 5)});
    check((bench.signal.read(status) & (halted | broke)) == (halted | broke), "BREAK arrête, même derrière un saut");
    check(bench.signal.read(0x04080000) == 0x10, "et le saut a lieu");
    check(!bench.interrupts.pending(RcpInterrupt::signal_processor), "sans interruption si elle n'est pas demandée");
    bench.signal.write(status, 0x5);
    bench.unit.run(10);
    check(bench.unit.reg(3) == 5, "le programme reprend où il en était");
    bench.signal.write(status, 0x100);
    bench.run({mips::nop});
    check(bench.interrupts.pending(RcpInterrupt::signal_processor), "interruption sur BREAK");

    SignalBench itself;
    itself.run({mips::addiu(1, 0, 2), mips::mtc0(1, 4), mips::addiu(3, 0, 5)});
    check((itself.signal.read(status) & (halted | broke)) == halted && itself.unit.reg(3) == 0, "il peut aussi s'arrêter par SP_STATUS");

    SignalBench step;
    step.signal.write(status, 0x40); // pas à pas
    step.run({mips::addiu(3, 3, 1), mips::addiu(3, 3, 1)});
    check(step.unit.reg(3) == 1 && !step.signal.running(), "pas à pas : une instruction, puis l'arrêt");
}

void program_drives_the_console() {
    SignalBench bench;
    bench.ram.write<std::uint32_t>(0x2008, 0xCAFEBABE);
    bench.unit.set_reg(1, 0x100);
    bench.unit.set_reg(2, 0x2008);
    bench.unit.set_reg(3, 7);
    bench.unit.set_reg(4, 0x00100000);
    bench.run({mips::mtc0(1, 0), mips::mtc0(2, 1), mips::mfc0(5, 0), mips::mtc0(3, 2), mips::mfc0(12, 0), mips::mfc0(11, 6),
               mips::mfc0(6, 0), mips::mtc0(3, 3), mips::mfc0(13, 6), mips::mfc0(7, 1), mips::mfc0(8, 7), mips::mfc0(9, 7),
               mips::mtc0(4, 8), mips::mfc0(10, 8)});
    const auto& unit = bench.unit;
    check(bench.data(0x100) == 0xCAFEBABE, "DMA demandé par le programme");
    check(unit.reg(5) == 0 && unit.reg(6) == 0x108, "l'adresse écrite n'est visible qu'une fois le transfert lancé");
    check(unit.reg(12) == 0x100, "un transfert qui vient de partir n'a pas encore avancé");
    check(unit.reg(7) == 0x2010, "un second transfert repart des adresses écrites, pas de la fin du premier");
    check(unit.reg(8) == 0 && unit.reg(9) == 1, "sémaphore partagé avec le processeur");
    check(unit.reg(10) == 0x00100000 && unit.reg(11) == 0, "registres du RDP ; DMA fini");
}

// Des programmes commencent à calculer dès que l'adresse du DMA a dépassé ce
// dont ils ont besoin, sans attendre la fin.
void program_follows_its_transfer() {
    SignalBench bench;
    const auto address_after = [&](Cycles time) {
        bench.scheduler.now = 1000 + time;
        return bench.signal.read_from_program(0x04040000);
    };
    bench.scheduler.now = 1000;
    bench.signal.write(0x04040000, 0);
    bench.signal.write(0x04040004, 0x3000);
    bench.signal.write(0x04040008, 0x010011FF); // deux rangées de 512 octets, 16 sautés entre elles
    const std::uint32_t early = address_after(100);
    check(early > 0 && early < 0x200 && (early & 7U) == 0, "l'adresse avance pendant le transfert");
    check(bench.signal.read(0x04040000) == 0x400, "le processeur, lui, le voit fini");
    check(address_after(200) > early, "et continue d'avancer");
    check(address_after(100'000) == 0x400, "jusqu'à la fin");
    check(bench.signal.read_from_program(0x04040004) == 0x3410, "rien n'est sauté après la dernière rangée");
}

void runs_beside_the_processor() {
    // Le processeur lance un programme qui compte sans fin.
    Bench bench;
    auto& bus = bench.machine.bus();
    bus.write<std::uint32_t>(0x04001000, mips::addiu(1, 1, 1));
    bus.write<std::uint32_t>(0x04001004, mips::beq(0, 0, -2));
    bus.write<std::uint32_t>(0x04001008, mips::nop);
    bus.write<std::uint32_t>(0x04080000, 0);
    bench.machine.run_field();
    check(bench.machine.signal_program().reg(1) == 0, "à l'arrêt, rien ne tourne");
    bus.write<std::uint32_t>(status, 1);
    bench.machine.run_field();
    const auto turns = bench.machine.signal_program().reg(1);
    // 62,5 MHz, trois instructions par tour, un soixantième de seconde.
    check(turns > 340'000 && turns < 350'000, "une instruction par cycle du RCP");
    bus.write<std::uint32_t>(status, 2);
    bench.machine.run_field();
    check(bench.machine.signal_program().reg(1) == turns, "arrêté par le processeur");
}

} // namespace

int main() {
    try {
        arithmetic_never_traps();
        memory_needs_no_alignment();
        branches_keep_their_delay_slot();
        break_stops_the_program();
        program_drives_the_console();
        program_follows_its_transfer();
        runs_beside_the_processor();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RSP, unité scalaire : OK\n";
    return 0;
}
