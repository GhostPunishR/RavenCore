#include "check.hpp"
#include "test_program.hpp"

#include <exception>
#include <iostream>

// Le TLB du VR4300 et les exceptions de traduction.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

constexpr std::uint32_t valid = 2;
constexpr std::uint32_t writable = 4;
constexpr std::uint32_t global = 1;

constexpr std::uint32_t page_of(std::uint32_t physical) { return (physical >> 12U) << 6U; }

unsigned exception_code(Bench& bench) { return static_cast<unsigned>(bench.system(SystemControl::cause) >> 2U) & 31U; }

void map(Bench& bench, std::uint32_t index, std::uint32_t mask, std::uint64_t high, std::uint32_t low0, std::uint32_t low1) {
    bench.cpu.system().tlb().write(index, mask, high, low0, low1);
    // Écrire EntryHi fait oublier les traductions déjà faites.
    bench.cpu.system().write(SystemControl::entry_high, bench.system(SystemControl::entry_high));
}

void pages_are_translated_in_pairs() {
    Bench bench;
    map(bench, 3, 0, 0x00400000, page_of(0x2000) | valid | writable | global, page_of(0x5000) | valid | global);
    bench.ram.write<std::uint32_t>(0x2010, 0x11111111);
    bench.ram.write<std::uint32_t>(0x5010, 0x22222222);
    bench.cpu.set_reg(1, 0x00400010);
    bench.cpu.set_reg(2, 0x00401010);
    bench.run({mips::lw(3, 1, 0), mips::lw(4, 2, 0), mips::sw(3, 1, 4)});
    check(bench.cpu.reg(3) == 0x11111111 && bench.cpu.reg(4) == 0x22222222, "page paire et page impaire");
    check(bench.ram.read<std::uint32_t>(0x2014) == 0x11111111, "écriture dans une page permise");

    bench.run({mips::sw(3, 2, 0)});
    check(exception_code(bench) == 1, "écrire dans une page protégée lève Mod");
    check(bench.ram.read<std::uint32_t>(0x5010) == 0x22222222, "et n'écrit rien");
    check(bench.cpu.program_counter() == 0xFFFFFFFF80000180ULL, "par le vecteur général");
}

void large_pages_use_the_mask() {
    Bench bench;
    map(bench, 0, 0x0001E000, 0x00800000, page_of(0x10000) | valid | global, page_of(0x20000) | valid | global);
    bench.ram.write<std::uint32_t>(0x1ABCC, 0x33333333);
    bench.ram.write<std::uint32_t>(0x2FFF0, 0x44444444);
    bench.cpu.set_reg(1, 0x0080ABCC);
    bench.cpu.set_reg(2, 0x0081FFF0);
    bench.run({mips::lw(3, 1, 0), mips::lw(4, 2, 0)});
    check(bench.cpu.reg(3) == 0x33333333 && bench.cpu.reg(4) == 0x44444444, "pages de 64 Kio");
}

void missing_pages_have_their_own_vector() {
    Bench bench;
    bench.cpu.set_reg(1, 0x00403000);
    bench.run({mips::lw(3, 1, 8)});
    check(exception_code(bench) == 2, "adresse absente du TLB : TLBL");
    check(bench.cpu.program_counter() == 0xFFFFFFFF80000000ULL, "vecteur de remplissage");
    check(bench.system(SystemControl::bad_address) == 0x00403008, "BadVAddr");
    check(bench.system(SystemControl::entry_high) == 0x00402000, "EntryHi reçoit la page double");
    check((bench.system(SystemControl::context) & 0x7FFFFFU) == 0x2010, "Context aussi, prêt pour une table de 16 octets");

    // Pendant une exception, le vecteur général sert.
    bench.run({mips::sw(3, 1, 0)});
    check(exception_code(bench) == 3 && bench.cpu.program_counter() == 0xFFFFFFFF80000180ULL, "TLBS imbriqué");

    // Une page présente mais invalide aussi.
    bench.cpu.system().write(SystemControl::status, 0x34000000);
    map(bench, 1, 0, 0x00402000, global, global);
    bench.run({mips::lw(3, 1, 0)});
    check(exception_code(bench) == 2 && bench.cpu.program_counter() == 0xFFFFFFFF80000180ULL, "page invalide");
}

void address_spaces_are_separate() {
    Bench bench;
    map(bench, 0, 0, 0x00400000 | 0x12, page_of(0x2000) | valid, page_of(0x3000) | valid);
    map(bench, 1, 0, 0x00400000 | 0x34, page_of(0x4000) | valid, page_of(0x5000) | valid);
    bench.ram.write<std::uint32_t>(0x2000, 1);
    bench.ram.write<std::uint32_t>(0x4000, 2);
    bench.cpu.set_reg(1, 0x00400000);
    bench.cpu.system().write(SystemControl::entry_high, 0x12);
    bench.run({mips::lw(3, 1, 0)});
    bench.cpu.system().write(SystemControl::entry_high, 0x34);
    bench.run({mips::lw(4, 1, 0)});
    check(bench.cpu.reg(3) == 1 && bench.cpu.reg(4) == 2, "chaque espace voit sa page");

    bench.cpu.system().write(SystemControl::entry_high, 0x00400034);
    bench.cpu.system().tlb_probe();
    check(bench.system(SystemControl::index) == 1, "TLBP retrouve l'entrée");
    bench.cpu.system().write(SystemControl::entry_high, 0x00600034);
    bench.cpu.system().tlb_probe();
    check(bench.system(SystemControl::index) == Tlb::no_match, "ou dit qu'elle manque");
}

void entries_are_read_back_as_stored() {
    Bench bench;
    auto& system = bench.cpu.system();
    system.write(SystemControl::index, 5);
    system.write(SystemControl::page_mask, 0x00014000); // une paire incomplète de chaque sorte
    system.write(SystemControl::entry_high, 0x12345000);
    system.write(SystemControl::entry_low0, 0x3FFFFFFF);
    system.write(SystemControl::entry_low1, 0x3FFFFFFE);
    system.tlb_write(false);
    system.tlb_read();
    check(bench.system(SystemControl::page_mask) == 0x0001E000, "chaque paire de bits du masque suit son bit haut");
    check(bench.system(SystemControl::entry_low0) == 0x03FFFFFE, "G demande les deux moitiés, et le numéro de page est tronqué");
    check((bench.system(SystemControl::entry_high) & 0x1E000U) == 0, "EntryHi perd les bits masqués");
}

void random_stays_above_wired() {
    Bench bench;
    bench.cpu.system().write(SystemControl::wired, 28);
    std::uint32_t seen = 0;
    for (int i = 0; i < 64; ++i) {
        bench.run({mips::nop});
        const auto value = bench.system(SystemControl::random);
        check(value >= 28 && value <= 31, "Random reste entre Wired et 31");
        seen |= 1U << (value - 28U);
    }
    check(seen == 15, "et passe par toutes ses valeurs");
}

} // namespace

int main() {
    try {
        pages_are_translated_in_pairs();
        large_pages_use_the_mask();
        missing_pages_have_their_own_vector();
        address_spaces_are_separate();
        entries_are_read_back_as_stored();
        random_stays_above_wired();
    } catch (const std::exception& error) {
        std::cerr << "n64_tlb_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
