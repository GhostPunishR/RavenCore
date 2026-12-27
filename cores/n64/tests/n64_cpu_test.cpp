#include "check.hpp"
#include "test_program.hpp"

#include <array>
#include <exception>
#include <iostream>
#include <string>

// Le VR4300 : calcul entier, branchements, accès mémoire et exceptions.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

constexpr std::uint64_t general_vector = 0xFFFFFFFF80000180ULL;

unsigned exception_code(Bench& bench) { return static_cast<unsigned>(bench.system(SystemControl::cause) >> 2U) & 31U; }

void registers_start_as_on_a_powered_console() {
    Bench bench;
    check(bench.system(SystemControl::status) == 0x34000000, "Status laissé par la PIF");
    check(bench.system(SystemControl::cause) == 0xB000007C, "Cause à l'allumage");
    check(bench.system(SystemControl::bad_address) == ~std::uint64_t{0}, "BadVAddr tout à un");
    check(bench.system(SystemControl::context) == 0x007FFFF0, "Context aussi, dans ses bits utiles");
    check(bench.system(SystemControl::config) == 0x7006E463, "Config");
}

void arithmetic_extends_32_bit_results() {
    Bench bench;
    bench.cpu.set_reg(1, 0x7FFFFFFF);
    bench.cpu.set_reg(2, 1);
    bench.run({mips::special(0x21, 3, 1, 2), mips::special(0x2D, 4, 1, 2)}); // ADDU, DADDU
    check(bench.cpu.reg(3) == 0xFFFFFFFF80000000ULL, "ADDU étend le signe de son résultat de 32 bits");
    check(bench.cpu.reg(4) == 0x80000000ULL, "DADDU garde 64 bits");

    bench.run({mips::special(0x20, 5, 1, 2)}); // ADD
    check(bench.cpu.reg(5) == 0 && exception_code(bench) == 12, "ADD qui déborde lève Overflow sans écrire");
    check(bench.cpu.program_counter() == general_vector, "l'exception saute à son vecteur");
}

void shifts_right_arithmetic_uses_all_64_bits() {
    Bench bench;
    bench.cpu.set_reg(1, 0x0000001280000000ULL);
    bench.run({mips::special(0x03, 2, 0, 1, 4), mips::special(0x02, 3, 0, 1, 4)});
    check(bench.cpu.reg(2) == 0x0000000028000000ULL, "SRA fait entrer les bits hauts du registre");
    check(bench.cpu.reg(3) == 0x0000000008000000ULL, "SRL ne prend que 32 bits");
}

void multiplications_and_divisions() {
    Bench bench;
    bench.cpu.set_reg(1, static_cast<std::uint64_t>(-5));
    bench.cpu.set_reg(2, 7);
    bench.run({mips::special(0x18, 0, 1, 2), mips::special(0x12, 3, 0, 0), mips::special(0x10, 4, 0, 0)});
    check(bench.cpu.reg(3) == static_cast<std::uint64_t>(-35) && bench.cpu.reg(4) == ~std::uint64_t{0}, "MULT signé");

    bench.cpu.set_reg(1, 0xFFFFFFFFFFFFFFFFULL);
    bench.cpu.set_reg(2, 0xFFFFFFFFFFFFFFFFULL);
    bench.run({mips::special(0x1D, 0, 1, 2), mips::special(0x12, 3, 0, 0), mips::special(0x10, 4, 0, 0)});
    check(bench.cpu.reg(3) == 1 && bench.cpu.reg(4) == 0xFFFFFFFFFFFFFFFEULL, "DMULTU rend les 128 bits du produit");
    bench.run({mips::special(0x1C, 0, 1, 2), mips::special(0x12, 3, 0, 0), mips::special(0x10, 4, 0, 0)});
    check(bench.cpu.reg(3) == 1 && bench.cpu.reg(4) == 0, "DMULT : (-1) × (-1) = 1");

    bench.cpu.set_reg(1, static_cast<std::uint64_t>(-9));
    bench.cpu.set_reg(2, 0);
    bench.run({mips::special(0x1A, 0, 1, 2), mips::special(0x12, 3, 0, 0), mips::special(0x10, 4, 0, 0)});
    check(bench.cpu.reg(3) == 1 && bench.cpu.reg(4) == static_cast<std::uint64_t>(-9), "DIV par zéro d'un négatif");

    bench.cpu.set_reg(1, 0xFFFFFFFF80000000ULL);
    bench.cpu.set_reg(2, ~std::uint64_t{0});
    bench.run({mips::special(0x1A, 0, 1, 2), mips::special(0x12, 3, 0, 0), mips::special(0x10, 4, 0, 0)});
    check(bench.cpu.reg(3) == 0xFFFFFFFF80000000ULL && bench.cpu.reg(4) == 0, "DIV du plus petit entier par -1");
    bench.cpu.set_reg(1, 0x8000000000000000ULL);
    bench.run({mips::special(0x1E, 0, 1, 2), mips::special(0x12, 3, 0, 0), mips::special(0x10, 4, 0, 0)});
    check(bench.cpu.reg(3) == 0x8000000000000000ULL && bench.cpu.reg(4) == 0, "DDIV du plus petit entier par -1");
}

void branches_run_their_delay_slot() {
    Bench bench;
    bench.run({mips::beq(0, 0, 2), mips::addiu(1, 1, 1), mips::addiu(1, 1, 16), mips::addiu(1, 1, 256)}, 3);
    check(bench.cpu.reg(1) == 257, "l'instruction après un branchement pris s'exécute, la suivante non");

    // BNEL non pris : l'instruction suivante est annulée.
    bench.cpu.set_reg(1, 0);
    bench.run({mips::immediate(0x15, 0, 0, 4), mips::addiu(1, 1, 1), mips::addiu(1, 1, 16)}, 2);
    check(bench.cpu.reg(1) == 16, "un branchement likely non pris annule l'instruction suivante");

    bench.cpu.set_reg(2, Bench::code_address + 0x100);
    bench.run({mips::special(0x09, 31, 2, 0), mips::nop});
    check(bench.cpu.program_counter() == Bench::code_address + 0x100, "JALR saute");
    check(bench.cpu.reg(31) == Bench::code_address + 8, "et note l'adresse après son instruction suivante");
}

void unaligned_words_are_read_and_written_in_two_parts() {
    Bench bench;
    bench.ram.write<std::uint64_t>(Bench::data, 0x0011223344556677ULL);
    bench.cpu.set_reg(1, Bench::data_address);
    bench.run({mips::immediate(0x22, 2, 1, 1), mips::immediate(0x26, 2, 1, 4)}); // LWL, LWR
    check(bench.cpu.reg(2) == 0x11223344, "LWL puis LWR lisent un mot décalé d'un octet");
    bench.run({mips::immediate(0x1A, 3, 1, 3), mips::immediate(0x1B, 3, 1, 10)}); // LDL, LDR
    check(bench.cpu.reg(3) == 0x3344556677000000ULL, "LDL puis LDR lisent un double mot décalé");

    bench.cpu.set_reg(4, 0xAABBCCDD);
    bench.run({mips::immediate(0x2A, 4, 1, 1), mips::immediate(0x2E, 4, 1, 4)}); // SWL, SWR
    check(bench.ram.read<std::uint64_t>(Bench::data) == 0x00AABBCCDD556677ULL, "SWL puis SWR écrivent un mot décalé");
}

void linked_stores_fail_after_an_exception_return() {
    Bench bench;
    bench.ram.write<std::uint32_t>(Bench::data, 5);
    bench.cpu.set_reg(1, Bench::data_address);
    bench.cpu.set_reg(2, 9);
    bench.run({mips::immediate(0x30, 3, 1, 0), mips::immediate(0x38, 2, 1, 0)}); // LL, SC
    check(bench.cpu.reg(3) == 5 && bench.cpu.reg(2) == 1 && bench.ram.read<std::uint32_t>(Bench::data) == 9, "SC réussit après LL");
    check(bench.system(SystemControl::load_linked) == Bench::data >> 4U, "LLAddr note la ligne lue");

    bench.cpu.set_reg(2, 12);
    bench.cpu.system().write(SystemControl::exception_pc, Bench::code_address + 8);
    bench.run({mips::immediate(0x30, 3, 1, 0), mips::eret, mips::immediate(0x38, 2, 1, 0)});
    check(bench.cpu.reg(2) == 0 && bench.ram.read<std::uint32_t>(Bench::data) == 9, "ERET fait échouer SC, qui n'écrit rien");
}

void exceptions_remember_where_to_return() {
    Bench bench;
    bench.run({mips::nop, mips::special(0x0C, 0, 0, 0)}); // SYSCALL
    check(bench.system(SystemControl::exception_pc) == Bench::code_address + 4, "EPC désigne l'instruction fautive");
    check(exception_code(bench) == 8 && (bench.system(SystemControl::cause) >> 31U & 1U) == 0, "Cause : SYSCALL, sans BD");
    check((bench.system(SystemControl::status) & SystemControl::exception_level) != 0, "EXL est levé");

    // Une seconde exception avant ERET ne change pas EPC.
    bench.run({mips::nop, mips::nop, mips::special(0x0D, 0, 0, 0)});
    check(exception_code(bench) == 9 && bench.system(SystemControl::exception_pc) == Bench::code_address + 4, "EPC tient bon");

    bench.cpu.system().write(SystemControl::status, 0x34000000);
    bench.run({mips::beq(0, 0, 4), mips::special(0x0C, 0, 0, 0)});
    check(bench.system(SystemControl::exception_pc) == Bench::code_address, "après un branchement, EPC désigne celui-ci");
    check((bench.system(SystemControl::cause) >> 31U & 1U) == 1, "et BD est levé");
    bench.run({mips::eret});
    check(bench.cpu.program_counter() == Bench::code_address, "ERET reprend à EPC");
    check((bench.system(SystemControl::status) & SystemControl::exception_level) == 0, "et baisse EXL");
}

void bad_addresses_are_reported() {
    Bench bench;
    bench.cpu.set_reg(1, Bench::data_address);
    bench.cpu.set_reg(2, 77);
    bench.run({mips::lw(2, 1, 2)});
    check(exception_code(bench) == 4 && bench.cpu.reg(2) == 77, "un LW mal aligné lève AdEL sans toucher au registre");
    check(bench.system(SystemControl::bad_address) == Bench::data_address + 2, "BadVAddr garde l'adresse");

    bench.cpu.system().write(SystemControl::status, 0x34000000);
    bench.cpu.set_reg(1, 0x0000000080002000ULL); // moitié haute mal étendue
    bench.run({mips::sw(2, 1, 0)});
    check(exception_code(bench) == 5, "KSEG0 veut une adresse étendue : AdES");
}

void coprocessors_can_be_switched_off() {
    Bench bench;
    bench.cpu.system().write(SystemControl::status, 0x10000000);
    bench.run({mips::cop1(16, 0, 0, 0)});
    check(exception_code(bench) == 11, "COP1 éteint lève « coprocesseur inutilisable »");
    check((bench.system(SystemControl::cause) >> 28U & 3U) == 1, "Cause.CE dit lequel");
    bench.cpu.system().write(SystemControl::status, 0x34000000);
    bench.run({0x7C000000});
    check(exception_code(bench) == 10, "un code inconnu lève « instruction réservée »");
}

void compare_raises_an_interrupt() {
    Bench bench;
    bench.cpu.system().write(SystemControl::count, 0xFFFFFFF0);
    bench.cpu.system().write(SystemControl::compare, 8);
    bench.cpu.system().write(SystemControl::status, 0x34008001);
    bench.run({mips::beq(0, 0, -1), mips::nop}, 1);
    bench.cpu.jump(Bench::code_address);
    bench.machine.run_field();
    check((bench.system(SystemControl::cause) & 0x8000U) != 0, "Count atteint Compare, même en repassant par zéro : IP7");
    check(bench.system(SystemControl::exception_pc) - Bench::code_address <= 4, "l'interruption coupe la boucle");
    bench.cpu.system().write(SystemControl::compare, 8);
    check((bench.system(SystemControl::cause) & 0x8000U) == 0, "écrire Compare l'acquitte");
}

// Une boucle qui n'attend qu'une interruption est sautée d'un coup : le
// processeur doit arriver au même endroit, à la même date, qu'en la parcourant.
void waiting_loops_are_skipped_exactly() {
    struct Loop {
        const char* name;
        std::uint32_t branch;
        std::uint32_t slot;
    };
    constexpr std::uint32_t jump_to_itself = 0x08000000U | ((static_cast<std::uint32_t>(Bench::code_address) & 0x0FFFFFFFU) >> 2U);
    const std::array<Loop, 3> loops{{{"branchement", mips::beq(0, 0, -1), mips::nop},
                                     {"saut", jump_to_itself, mips::nop},
                                     {"compteur dans la boucle", mips::beq(0, 0, -1), mips::addiu(1, 1, 1)}}};
    for (const auto& loop : loops) {
        for (const Cycles wait : {2U, 4U, 6U, 1000U, 1001U, 1002U, 1003U}) {
            Bench skipped, walked;
            for (Bench* bench : {&skipped, &walked}) {
                bench->run({loop.branch, loop.slot}, 1);
                bench->cpu.jump(Bench::code_address);
                bench->machine.scheduler().at(Event::video_interrupt, bench->machine.scheduler().now + wait);
            }
            skipped.cpu.run();
            while (walked.machine.scheduler().now < walked.machine.scheduler().next()) walked.cpu.step();
            check(skipped.machine.save_state() == walked.machine.save_state(), std::string(loop.name) + ", attente de " + std::to_string(wait));
        }
    }
}

} // namespace

int main() {
    try {
        registers_start_as_on_a_powered_console();
        arithmetic_extends_32_bit_results();
        shifts_right_arithmetic_uses_all_64_bits();
        multiplications_and_divisions();
        branches_run_their_delay_slot();
        unaligned_words_are_read_and_written_in_two_parts();
        linked_stores_fail_after_an_exception_return();
        exceptions_remember_where_to_return();
        bad_addresses_are_reported();
        coprocessors_can_be_switched_off();
        compare_raises_an_interrupt();
        waiting_loops_are_skipped_exactly();
    } catch (const std::exception& error) {
        std::cerr << "n64_cpu_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
