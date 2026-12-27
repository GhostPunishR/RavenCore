#include "check.hpp"
#include "test_program.hpp"

#include <ravenemu/state_archive.hpp>

#include <array>
#include <exception>
#include <iostream>
#include <random>
#include <string>
#include <utility>
#include <vector>

// La boucle courte du VR4300 (cpu/quick_run.cpp) contre step(), instruction par
// instruction : mêmes registres, même mémoire et même heure, sur des
// programmes tirés au hasard qui passent sans cesse de l'une à l'autre.

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

namespace {

constexpr std::uint32_t code_start = 0x1000; // deux pages
constexpr std::uint32_t code_words = 0x800;

// Registres 16 à 27 : adresses et valeurs que les programmes ne changent pas.
constexpr std::array<std::uint64_t, 12> fixed_registers{
    0xFFFFFFFF80004000ULL, // données
    0xFFFFFFFF80001800ULL, // le programme lui-même
    0xFFFFFFFFA4000100ULL, // un circuit : la DMEM
    0x0000000000010000ULL, // page du TLB
    0x0000000000020000ULL, // page du TLB, en lecture seule
    0xFFFFFFFF80004003ULL, // adresse impaire
    0x0000000000400000ULL, // le programme, par le TLB
    0xFFFFFFFF80001400ULL, // et par son adresse directe
    0x0000000000000300ULL, // Cause : deux interruptions du programme
    0x0000000034000301ULL, // Status : interruptions permises
    0x0000000010000000ULL, // Status : coprocesseur 1 éteint
    0x0000000034000000ULL,
};

class ProgramWriter {
public:
    explicit ProgramWriter(std::uint32_t seed) : generator_(seed) {}

    std::uint32_t below(std::uint32_t limit) { return static_cast<std::uint32_t>(generator_() % limit); }

    std::uint32_t instruction() {
        const unsigned kind = below(100);
        if (kind < 35) return register_operation();
        if (kind < 50) return mips::immediate(8U + below(8), target(), any(), offset());
        if (kind < 72) return memory_access();
        if (kind < 86) return branch();
        if (kind < 98) return float_operation();
        // Cause ou Status : interruptions et coprocesseur 1.
        return below(2) == 0 ? mips::mtc0(24, SystemControl::cause) : mips::mtc0(25U + below(3), SystemControl::status);
    }

private:
    template <std::size_t count>
    unsigned one_of(const std::array<unsigned, count>& values) { return values[below(count)]; }
    unsigned target() { return below(16); }
    unsigned any() { return below(20); }
    int offset() { return static_cast<int>(below(0x10000)); }

    std::uint32_t register_operation() {
        const std::uint32_t op = mips::special(below(64), target(), any(), any(), below(32));
        // Un saut vers un registre quelconque quitterait le programme.
        const unsigned function = op & 0x3FU;
        return function == 0x08 || function == 0x09 ? mips::special(0x21, target(), any(), any()) : op;
    }
    std::uint32_t memory_access() {
        constexpr std::array<unsigned, 26> codes{0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2E,
                                                 0x2F, 0x30, 0x31, 0x35, 0x37, 0x38, 0x39, 0x3D, 0x3F, 0x1A, 0x1B, 0x23, 0x2B};
        const unsigned kind = below(20);
        const unsigned base = kind < 12 ? 16U : 16U + below(6);
        const int place = static_cast<int>(below(0x200)) - 0x100;
        return mips::immediate(one_of(codes), target(), base, below(8) == 0 ? place : place & ~7);
    }
    std::uint32_t branch() {
        const int away = static_cast<int>(below(40)) - 20;
        switch (below(6)) {
        case 0: return mips::immediate(0x01, one_of(std::array<unsigned, 8>{0, 1, 2, 3, 16, 17, 18, 19}), any(), away);
        case 1: return ((2U + below(2)) << 26U) | ((code_start / 4U + below(code_words)) & 0x03FFFFFFU);
        case 2: return mips::special(8U + below(2), 15, 22U + below(2), 0);
        case 3: return 0x45000000U | (below(4) << 16U) | (static_cast<std::uint32_t>(away) & 0xFFFFU);
        default: return mips::immediate(one_of(std::array<unsigned, 8>{4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17}), below(4), below(4), away);
        }
    }
    std::uint32_t float_operation() {
        if (below(3) == 0) return 0x44000000U | (one_of(std::array<unsigned, 6>{0, 1, 2, 4, 5, 6}) << 21U) | (target() << 16U) | ((below(16) == 0 ? 31U : below(32)) << 11U);
        return mips::cop1(one_of(std::array<unsigned, 6>{16, 16, 17, 17, 20, 21}), below(64), below(32), below(32), below(32));
    }

    std::mt19937 generator_;
};

struct Player {
    Bench bench;

    explicit Player(std::uint32_t seed) {
        ProgramWriter program{seed};
        for (std::uint32_t i = 0; i < code_words; ++i) bench.ram.write<std::uint32_t>(code_start + i * 4U, program.instruction());
        for (std::uint32_t at = 0x3F00; at < 0x4200; at += 4) bench.ram.write<std::uint32_t>(at, program.below(0x7FFFFFFF) * 2U + 1U);
        // Exceptions : passer l'instruction, et rendre Cause et Status à leur départ.
        const std::array<std::uint32_t, 8> handler{mips::mfc0(27, SystemControl::exception_pc), mips::addiu(27, 27, 4),
                                                   mips::mtc0(27, SystemControl::exception_pc), mips::mtc0(0, SystemControl::cause),
                                                   mips::lui(27, 0x3400), mips::ori(27, 27, 2), mips::mtc0(27, SystemControl::status), mips::eret};
        for (const std::uint32_t vector : {0x000U, 0x080U, 0x180U}) {
            for (std::uint32_t i = 0; i < handler.size(); ++i) bench.ram.write<std::uint32_t>(vector + i * 4U, handler[i]);
        }
        map(0, 0x00010000, 0x6000, true);
        map(1, 0x00020000, 0x6000, false);
        map(2, 0x00400000, code_start, true);
        for (unsigned i = 0; i < 16; ++i) bench.cpu.set_reg(i, mixed(program));
        for (unsigned i = 0; i < fixed_registers.size(); ++i) bench.cpu.set_reg(16U + i, fixed_registers[i]);
        bench.cpu.jump(fixed_registers[7]);
    }

    static std::uint64_t mixed(ProgramWriter& program) {
        const auto value = static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(program.below(0x7FFFFFFF) * 2U)));
        return program.below(4) == 0 ? value * 0x100000001ULL : program.below(3) == 0 ? value & 0xFU : value;
    }
    void map(unsigned entry, std::uint32_t address, std::uint32_t physical, bool writable) {
        auto& system = bench.cpu.system();
        const auto half = [&](std::uint32_t page) { return (page >> 6U) | (writable ? 7U : 3U); };
        system.write(SystemControl::index, entry);
        system.write(SystemControl::page_mask, 0);
        system.write(SystemControl::entry_high, address);
        system.write(SystemControl::entry_low0, half(physical));
        system.write(SystemControl::entry_low1, half(physical + 0x1000U));
        system.tlb_write(false);
    }
    // Le matériel ne fait rien : seule compte la date où s'arrêter.
    void stop_after(Cycles delay) {
        auto& scheduler = bench.machine.scheduler();
        for (std::size_t event = 0; event < event_count; ++event) scheduler.cancel(static_cast<Event>(event));
        scheduler.after(Event::video_interrupt, delay);
    }
    [[nodiscard]] std::vector<std::uint8_t> processor() {
        ravenemu::detail::BinaryWriter out;
        ravenemu::state::Writer writer{out};
        writer(bench.cpu);
        return std::move(out).take();
    }
};

void both_loops_agree(std::uint32_t seed) {
    Player quick{seed}, exact{seed};
    ProgramWriter chance{~seed};
    const Cycles start = quick.bench.machine.scheduler().now;
    for (unsigned round = 0; round < 400; ++round) {
        const Cycles delay = 1U + chance.below(chance.below(4) == 0 ? 2000 : 60);
        quick.stop_after(delay);
        exact.stop_after(delay);
        quick.bench.cpu.run();
        auto& scheduler = exact.bench.machine.scheduler();
        while (scheduler.now < scheduler.next()) exact.bench.cpu.step();
        check(quick.bench.machine.scheduler().now == scheduler.now, "même heure, programme " + std::to_string(seed));
        check(quick.processor() == exact.processor(), "même processeur, programme " + std::to_string(seed) + ", tour " + std::to_string(round));
    }
    check(quick.bench.machine.scheduler().now > start + 10'000, "les deux ont avancé");
    check(quick.bench.machine.save_state() == exact.bench.machine.save_state(), "même console, programme " + std::to_string(seed));
}

} // namespace

int main() {
    try {
        for (std::uint32_t seed = 1; seed <= 40; ++seed) both_loops_agree(seed);
    } catch (const std::exception& error) {
        std::cerr << "n64_quick_run_test : " << error.what() << '\n';
        return 1;
    }
    std::cout << "VR4300, boucle courte : OK\n";
    return 0;
}
