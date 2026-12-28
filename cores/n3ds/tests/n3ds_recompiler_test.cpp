#include "recompiled_machine.hpp"

#include "check.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

// Le code recompilé doit faire exactement ce que fait l'interpréteur. Des programmes
// tirés au hasard passent par les deux, avec les mêmes registres et la même mémoire ;
// tout ce qui en sort est comparé. Le générateur est fixe : un échec se rejoue.
namespace {

using namespace ravenemu::n3ds;
using ravenemu::n3ds::testing::RecompiledMachine;
using ravenemu::testing::check;

class Random {
public:
    explicit Random(std::uint64_t seed) noexcept : state_(seed * 0x9e37'79b9'7f4a'7c15ULL + 1U) {}
    std::uint32_t next() noexcept {
        state_ ^= state_ << 13U;
        state_ ^= state_ >> 7U;
        state_ ^= state_ << 17U;
        return static_cast<std::uint32_t>(state_ >> 16U);
    }
    std::uint32_t below(std::uint32_t limit) noexcept { return next() % limit; }
    bool one_in(std::uint32_t chances) noexcept { return below(chances) == 0; }
    std::uint32_t pick(std::initializer_list<std::uint32_t> values) noexcept { return values.begin()[below(static_cast<std::uint32_t>(values.size()))]; }

private:
    std::uint64_t state_;
};

constexpr std::uint32_t stop = 0xef00'0000U;  // svc 0
constexpr unsigned base_register = 10;        // montre les données ; R11 aussi, R13 est la pile
constexpr unsigned loop_register = 9;         // tours restants
constexpr std::size_t length = 40;            // instructions d'un programme
constexpr std::uint32_t shared_place = 0x1000'0000U;

// --- Instructions ARM ---

// Un registre que le programme peut perdre : ni base, ni pile, ni le compte de tours.
std::uint32_t any(Random& random) { return random.pick({0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 14}); }
std::uint32_t source(Random& random) { return random.one_in(12) ? random.below(16) : any(random); }
std::uint32_t base(Random& random) { return random.one_in(3) ? 11 : base_register; }
std::uint32_t condition(Random& random) { return (random.one_in(4) ? random.below(14) : 14U) << 28U; }

std::uint32_t data_processing(Random& random) {
    const auto operation = random.below(16);
    const auto flags = operation >= 8 && operation <= 11 ? 1U : random.below(2);
    auto opcode = (operation << 21U) | (flags << 20U) | (source(random) << 16U) | (any(random) << 12U);
    switch (random.below(3)) {
    case 0: return opcode | 0x0200'0000U | (random.one_in(2) ? random.below(256) : random.below(0x1000));
    case 1: return opcode | (random.pick({0, 1, 7, 8, 16, 24, 31, random.below(32)}) << 7U) | (random.below(4) << 5U) | source(random);
    default: return opcode | (any(random) << 8U) | (random.below(4) << 5U) | 0x10U | any(random);
    }
}

std::uint32_t multiplication(Random& random) {
    const auto registers = (any(random) << 16U) | (any(random) << 12U) | (any(random) << 8U) | any(random);
    switch (random.below(6)) {
    case 0: return 0x0000'0090U | (random.below(4) << 20U) | registers;
    case 1: return 0x0080'0090U | (random.below(8) << 20U) | registers;
    case 2: return 0x0040'0090U | registers;
    case 3: return 0x0100'0080U | (random.below(4) << 21U) | (random.below(4) << 5U) | registers;
    case 4:
        if (random.one_in(2)) return 0x0740'0010U | (random.below(4) << 5U) | registers;
        return 0x0700'0010U | (random.below(4) << 5U) | registers | (random.one_in(3) ? 0xf000U : 0U);
    default: return 0x0750'0010U | (random.pick({0, 1, 6, 7}) << 5U) | registers | (random.one_in(3) ? 0xf000U : 0U);
    }
}

std::uint32_t media(Random& random) {
    const auto rn = any(random) << 16U;
    const auto rd = any(random) << 12U;
    const auto rm = any(random);
    switch (random.below(8)) {
    case 0: return 0x0680'0070U | (random.pick({0, 2, 3, 4, 6, 7}) << 20U) | (random.one_in(2) ? 0xf'0000U : rn) | rd | (random.below(4) << 10U) | rm;
    case 1: return 0x0680'0010U | rn | rd | (random.below(32) << 7U) | (random.below(2) << 6U) | rm;
    case 2: return 0x06bf'0f30U | rd | (random.below(2) << 7U) | rm;
    case 3: return 0x06ff'0fb0U | rd | rm;
    case 4: return 0x06a0'0010U | (random.below(2) << 22U) | (random.below(32) << 16U) | rd | (random.below(32) << 7U) | (random.below(2) << 6U) | rm;
    case 5: return 0x016f'0f10U | rd | rm;
    case 6: return 0x0600'0f10U | (random.pick({1, 2, 3, 5, 6, 7}) << 20U) | rn | rd | (random.pick({0, 1, 2, 3, 4, 7}) << 5U) | rm;
    default: return random.one_in(2) ? 0x0680'0fb0U | rn | rd | rm : 0x0100'0050U | (random.below(4) << 21U) | rn | rd | rm;
    }
}

std::uint32_t memory_access(Random& random) {
    const auto rn = base(random) << 16U;
    const auto rd = any(random) << 12U;
    const auto direction = random.below(2) << 23U;
    // Un accès aligné la plupart du temps, comme dans un vrai programme.
    const auto offset = random.below(256) * (random.one_in(8) ? 1U : 4U);
    const auto half = [](std::uint32_t value) { return ((value & 0xf0U) << 4U) | (value & 15U); };
    switch (random.below(8)) {
    case 0:
    case 1: return 0x0500'0000U | direction | rn | rd | offset | (random.below(2) << 20U) | (random.one_in(3) ? 1U << 22U : 0U);
    case 2: return 0x0140'00b0U | direction | rn | rd | half(offset & 0xffU) | (random.below(2) << 20U);
    case 3: return 0x0150'00d0U | direction | rn | rd | half(offset & 0xffU) | (random.below(2) << 5U);
    case 4: return 0x0140'00d0U | direction | rn | (random.pick({0, 2, 4, 6, 8}) << 12U) | half(random.below(32) * 8U) | (random.below(2) << 5U);
    case 5: return 0x0410'0000U | direction | rd | (13U << 16U) | (random.one_in(2) ? 4U : 0U);
    case 6: return 0x0590'0000U | (15U << 16U) | rd | (random.below(16) * 4U);
    default: return 0x0180'0f90U | (random.below(8) << 20U) | rn | rd | any(random);
    }
}

std::uint32_t several_words(Random& random) {
    const auto list = random.next() & 0x53ffU;
    const auto kept = list == 0 ? 1U : list;
    if (random.one_in(2)) return random.one_in(2) ? 0x092d'0000U | kept : 0x08bd'0000U | kept;
    // La base peut être dans la liste : un registre perdu qui la recopie.
    return 0x0800'0000U | (random.below(4) << 23U) | (random.below(2) << 20U) | (base(random) << 16U) | (kept & 0x3ffU);
}

std::uint32_t float_operation(Random& random) {
    const auto wide = random.one_in(4) ? 0x100U : 0U;
    const auto registers = (random.below(16) << 16U) | (random.below(16) << 12U) | random.below(16) |
                           (wide != 0 ? 0U : (random.below(2) << 22U) | (random.below(2) << 7U) | (random.below(2) << 5U));
    const auto transfer = 0x0c00'0a00U | wide | (random.below(8) << 13U) | (base(random) << 16U);
    switch (random.below(12)) {
    case 0:
    case 1:
    case 2:
    case 3:
    case 4: return 0x0e00'0a00U | wide | (random.pick({0, 0, 1, 1, 2, 2, 3, 3, 8}) << 20U) | (random.below(2) << 6U) | registers;
    case 5: return 0x0eb0'0a40U | wide | (registers & 0x0040'f02fU) | (random.below(2) << 16U) | (random.below(2) << 7U);
    case 6: return 0x0eb4'0a40U | wide | (registers & 0x0040'f02fU) | (random.below(2) << 16U) | (random.below(2) << 7U);
    case 7: return 0x0eb7'0ac0U | wide | (registers & 0x0040'f02fU);
    case 8: return 0x0eb8'0a40U | wide | (random.pick({0, 4, 5}) << 16U) | (registers & 0x0040'f02fU) | (random.below(2) << 7U);
    case 9: return 0x0e00'0a10U | (random.below(2) << 20U) | (random.below(16) << 16U) | (any(random) << 12U) | (random.below(2) << 7U);
    case 10: return transfer | (random.one_in(2) ? 0x0100'0000U : 0x0080'0000U) | (random.below(2) << 20U) | random.below(17);
    default: return 0x0c40'0a10U | wide | (random.below(2) << 20U) | (any(random) << 16U) | (any(random) << 12U) | random.below(16);
    }
}

std::uint32_t arm_instruction(Random& random, std::size_t position, std::uint32_t mix) {
    if (random.one_in(12)) {
        // Un saut vers l'avant, parfois un appel ; jamais au-delà de la fin.
        const auto left = static_cast<std::uint32_t>(length - position);
        const auto distance = 1U + random.below(std::min(left, 8U));
        return condition(random) | 0x0a00'0000U | (random.one_in(4) ? 1U << 24U : 0U) | ((distance - 2U) & 0x00ff'ffffU);
    }
    if (mix == 1 && random.one_in(6)) return condition(random) | 0x0ef1'fa10U;  // FMSTAT
    switch (mix == 1 ? 5 + random.below(3) : random.below(6)) {
    case 0:
    case 1: return condition(random) | data_processing(random);
    case 2: return condition(random) | multiplication(random);
    case 3: return condition(random) | media(random);
    case 4: return condition(random) | memory_access(random);
    case 5: return condition(random) | (random.one_in(2) ? several_words(random) : memory_access(random));
    default: return condition(random) | float_operation(random);
    }
}

// --- Instructions Thumb : R0 à R4 se perdent, R5 à R7 montrent les données ---

std::uint32_t thumb_instruction(Random& random, std::size_t position) {
    const auto low = random.below(5);
    const auto rs = random.below(5);
    const auto pointer = 5U + random.below(3);
    const auto load = random.below(2) << 11U;
    switch (random.below(14)) {
    case 0: return (random.below(3) << 11U) | (random.below(32) << 6U) | (rs << 3U) | low;
    case 1: return 0x1800U | (random.below(4) << 9U) | (random.below(5) << 6U) | (rs << 3U) | low;
    case 2: return 0x2000U | (random.below(4) << 11U) | (low << 8U) | random.below(256);
    case 3:
    case 4: return 0x4000U | (random.below(16) << 6U) | (rs << 3U) | low;
    case 5: return 0x4400U | (random.below(3) << 8U) | (random.pick({0, 1, 2, 3, 4, 8, 9, 12, 14, 15}) << 3U) | (random.one_in(3) ? 0x84U : low);
    case 6: return 0x4800U | (low << 8U) | random.below(8);
    case 7: return 0x6000U | (random.below(2) << 12U) | load | (random.below(32) << 6U) | (pointer << 3U) | low;
    case 8: return 0x8000U | load | (random.below(32) << 6U) | (pointer << 3U) | low;
    case 9: return 0x9000U | load | (low << 8U) | random.below(64);
    case 10: return random.one_in(2) ? 0xa000U | load | (low << 8U) | random.below(256) : 0xb000U | (random.below(2) << 7U) | random.below(4);
    case 11: return random.one_in(2) ? 0xb400U | load | (1U + random.below(31)) : 0xc000U | load | (pointer << 8U) | (1U + random.below(255));
    case 12: return random.one_in(3) ? 0xba00U | (random.pick({0, 1, 3}) << 6U) | (rs << 3U) | low : 0xb200U | (random.below(4) << 6U) | (rs << 3U) | low;
    default: {
        const auto left = static_cast<std::uint32_t>(2 * length - position);
        const auto distance = std::min(left, 1U + random.below(8));
        return 0xd000U | (random.below(14) << 8U) | ((distance - 2U) & 0xffU);
    }
    }
}

// --- Départ et comparaison ---

std::uint32_t interesting(Random& random) {
    return random.pick({0, 1, 2, 31, 32, 33, 64, 255, 0x7fff'ffffU, 0x8000'0000U, 0xffff'ffffU, 0xffff'0000U, random.below(256), random.next(),
                        random.next(), random.next()});
}
std::uint32_t interesting_float(Random& random) {
    const auto sign = random.next() & 0x8000'0000U;
    return sign | random.pick({0, 1, 0x007f'ffffU, 0x0080'0000U, 0x3f80'0000U, 0x4000'0000U, 0x4b00'0001U, 0x4f00'0000U, 0x7f7f'ffffU, 0x7f80'0000U,
                               0x7fc0'1234U, 0x7f80'0001U, 0x3f80'0000U + random.below(0x0100'0000U), 0x3f00'0000U + random.below(0x0200'0000U),
                               random.next() & 0x7fff'ffffU});
}

void prepare(Thread& thread, Random& random, bool thumb) {
    for (unsigned index = 0; index < 15; ++index) thread.registers.r[index] = interesting(random);
    const auto place = [&random] { return RecompiledMachine::data + page_size + 4U * random.below(2 * page_size / 4U); };
    thread.registers.r[base_register] = place();
    thread.registers.r[11] = place();
    thread.registers.r[13] = place();
    thread.registers.r[loop_register] = 1U + random.below(6);
    if (thumb)
        for (unsigned index = 5; index < 8; ++index) thread.registers.r[index] = place();
    thread.registers.n = random.one_in(2);
    thread.registers.z = random.one_in(2);
    thread.registers.c = random.one_in(2);
    thread.registers.v = random.one_in(2);
    thread.registers.ge = static_cast<std::uint8_t>(random.below(16));
    thread.registers.mode = ravenemu::arm::mode::user;
    thread.registers.thumb = thumb;
    thread.pc = RecompiledMachine::code;
    for (unsigned index = 0; index < 32; ++index) thread.floats.set_word(index, interesting_float(random));
    thread.floats.set_control(random.one_in(2) ? 0x0300'0000U : random.below(16) << 22U);
    thread.local_storage = RecompiledMachine::data;
}

std::string compare(const RecompiledMachine& expected, const RecompiledMachine& found, bool flags) {
    Thread left{0, 0, 0};
    Thread right{0, 0, 0};
    expected.processor.store(left);
    found.processor.store(right);
    for (unsigned index = 0; index < 15; ++index)
        if (left.registers.r[index] != right.registers.r[index]) return "R" + std::to_string(index);
    if (left.pc != right.pc || left.registers.thumb != right.registers.thumb) return "adresse";
    if (flags && (left.registers.cpsr() != right.registers.cpsr())) return "drapeaux";
    for (unsigned index = 0; index < 32; ++index)
        if (left.floats.word(index) != right.floats.word(index)) return "S" + std::to_string(index);
    if (left.floats.control() != right.floats.control()) return "FPSCR";
    if (expected.executed != found.executed) return "durée";
    if (expected.fault != found.fault) return "faute";
    return expected.data_bytes() == found.data_bytes() ? std::string{} : std::string{"mémoire"};
}

void describe(const RecompiledMachine& expected, const RecompiledMachine& found, const std::vector<std::uint32_t>& program) {
    Thread left{0, 0, 0};
    Thread right{0, 0, 0};
    expected.processor.store(left);
    found.processor.store(right);
    for (const auto word : program) std::fprintf(stderr, "%08x ", static_cast<unsigned>(word));
    for (unsigned index = 0; index < 15; ++index)
        std::fprintf(stderr, "\nR%-2u %08x %08x", index, static_cast<unsigned>(left.registers.r[index]), static_cast<unsigned>(right.registers.r[index]));
    std::fprintf(stderr, "\nPC  %08x %08x\nCPSR %08x %08x\nFPSCR %08x %08x\ndurée %llu %llu\n%s\n%s\n", static_cast<unsigned>(left.pc),
                 static_cast<unsigned>(right.pc), static_cast<unsigned>(left.registers.cpsr()), static_cast<unsigned>(right.registers.cpsr()),
                 static_cast<unsigned>(left.floats.control()), static_cast<unsigned>(right.floats.control()),
                 static_cast<unsigned long long>(expected.executed), static_cast<unsigned long long>(found.executed), expected.fault.c_str(),
                 found.fault.c_str());
}

enum Mix : std::uint32_t { integers, floats, thumb, mix_count };

std::vector<std::uint32_t> make_program(Random& random, std::uint32_t mix) {
    std::vector<std::uint32_t> program(length + 24, stop);
    if (mix == thumb) {
        for (std::size_t index = 0; index < length; ++index)
            program[index] = thumb_instruction(random, 2 * index) | (thumb_instruction(random, 2 * index + 1) << 16U);
        // bx pc ; nop, puis en ARM : subs r9, r9, #1 ; ldrne lr, [pc, #4] ; bxne lr ; svc 0
        constexpr std::array ending{0x46c0'4778U, 0xe259'9001U, 0x159f'e004U, 0x112f'ff1eU, stop, RecompiledMachine::code | 1U};
        std::copy(ending.begin(), ending.end(), program.begin() + length);
    } else {
        for (std::size_t index = 0; index < length; ++index) program[index] = arm_instruction(random, index, mix);
        program[length] = 0xe259'9001U;                                                               // subs r9, r9, #1
        program[length + 1] = 0x1a00'0000U | ((0U - (static_cast<std::uint32_t>(length) + 3U)) & 0x00ff'ffffU);  // bne, au début
    }
    return program;
}

class Comparison {
public:
    Comparison(RecompiledMachine& interpreter, RecompiledMachine& recompiled) : interpreter_(interpreter), recompiled_(recompiled) {}

    void run(std::uint64_t seed) {
        Random random{seed};
        const auto mix = random.below(mix_count);
        const auto program = make_program(random, mix);
        std::vector<std::uint8_t> bytes(RecompiledMachine::data_size);
        for (std::size_t index = 0; index < bytes.size(); index += 4) {
            const auto word = mix == floats ? interesting_float(random) : interesting(random);
            std::memcpy(bytes.data() + index, &word, 4);
        }
        Thread thread{0, 0, 0};
        prepare(thread, random, mix == thumb);
        for (auto* machine : {&interpreter_, &recompiled_}) {
            machine->write_code(program);
            machine->space.write_bytes(RecompiledMachine::data, bytes);
            machine->start(thread);
        }
        // Les mêmes tranches des deux côtés : elles coupent les blocs n'importe où.
        for (int turn = 0; turn < 40; ++turn) {
            const auto cycles = random.one_in(3) ? 1U + random.below(60) : 4000U;
            const auto continues = interpreter_.run(cycles);
            recompiled_.run(cycles);
            // Un drapeau que plus rien ne lira n'est pas tenu à jour en route.
            const auto difference = compare(interpreter_, recompiled_, !continues && interpreter_.fault.empty());
            if (!difference.empty()) {
                describe(interpreter_, recompiled_, program);
                check(false, "programme " + std::to_string(seed) + " (" + std::to_string(mix) + ") : " + difference);
            }
            if (!continues) return;
        }
    }

private:
    RecompiledMachine& interpreter_;
    RecompiledMachine& recompiled_;
};

// Tout bloc se compile, dans la place prévue. Ce test sert aussi sur les hôtes qui
// n'exécutent pas le résultat.
void generated_code() {
    RecompiledMachine machine{false};
    const auto layout = machine.processor.layout();
    const recompiler::Stubs stubs{0, 1, 2, 3};
    recompiler::BlockCompiler compiler{machine.memory, layout, stubs};
    std::size_t largest = 0;
    for (std::uint64_t seed = 1; seed <= 900; ++seed) {
        Random random{seed};
        const auto mix = static_cast<std::uint32_t>(seed % mix_count);
        machine.write_code(make_program(random, mix));
        for (std::uint32_t place = 0; place < length * 4U; place += 28) {
            check(compiler.compile((RecompiledMachine::code + place) | (mix == thumb ? 1U : 0U), 1000), "bloc compilé");
            largest = std::max(largest, compiler.code().size());
        }
    }
    check(largest > 200 && largest <= recompiler::Recompiler::largest_block / 2U, "taille des blocs : " + std::to_string(largest));
}

// Un code que le programme peut modifier ne se recompile pas : il doit se voir
// changer à l'instant.
void changing_code() {
    constexpr std::array<std::uint32_t, 8> program{
        0xe59f'1014U,  // ldr r1, [pc, #20]   le dernier mot
        0xe28f'2008U,  // add r2, pc, #8      l'avant-avant-dernier
        0xe582'1000U,  // str r1, [r2]
        0xea00'0000U,  // b, deux instructions plus loin
        stop,
        0xe3a0'0001U,  // mov r0, #1, qui devient mov r0, #2
        stop,
        0xe3a0'0002U,
    };
    constexpr auto everything = static_cast<Access>(7);
    RecompiledMachine machine{true};
    Thread thread{0, 0, 0};
    thread.registers.mode = ravenemu::arm::mode::user;
    thread.pc = RecompiledMachine::code;
    machine.write_code(program, everything);
    check(!machine.memory.fixed_code(RecompiledMachine::code), "page de code inscriptible");
    machine.start(thread);
    machine.run(100);
    Thread after{0, 0, 0};
    machine.processor.store(after);
    check(machine.stopped && machine.fault.empty() && after.registers.r[0] == 2, "code modifié par le programme");

    // La même page, vue ailleurs en écriture, n'est pas plus sûre.
    auto& memory = machine.memory;
    const auto version = memory.code_version();
    memory.protect(RecompiledMachine::code, RecompiledMachine::code_size, Access::read_execute);
    check(memory.fixed_code(RecompiledMachine::code) && memory.code_version() != version, "page de code protégée");
    const auto before = memory.code_version();
    memory.map_system(shared_place, memory.physical_address(RecompiledMachine::code), page_size, PageState::shared, Access::read_write);
    check(!memory.fixed_code(RecompiledMachine::code) && memory.code_version() != before, "page de code inscriptible par une autre adresse");
    check(memory.fixed_code(RecompiledMachine::code + page_size), "page voisine");
    memory.map_system(shared_place, memory.physical_address(RecompiledMachine::code), page_size, PageState::shared, Access::read);
    check(memory.fixed_code(RecompiledMachine::code), "vue ailleurs en lecture seule");
    const auto data_only = memory.code_version();
    memory.protect(RecompiledMachine::data, page_size, Access::read);
    check(memory.code_version() == data_only && !memory.fixed_code(RecompiledMachine::data), "les données ne comptent pas");
    check(!memory.fixed_code(0) && !memory.fixed_code(0xffff'fffcU), "adresses sans mémoire");
}

// Toutes les façons de sauter, que le tirage au hasard n'atteint pas : BL, BLX vers
// une adresse et vers un registre, BX, MOV PC, ADD PC (table de sauts), LDR PC, LDM
// et POP avec PC, conditionnels ou non, entre ARM et Thumb. R0 change à chaque
// passage, donc un détour s'y verrait. Assemblé par GNU as pour l'adresse du code.
void jumps(RecompiledMachine& machine, RecompiledMachine& reference) {
    static constexpr auto program = std::to_array<std::uint32_t>({
        0xe3a0'0001U, 0xe3a0'4602U, 0xeb00'0033U, 0xe080'0080U, 0xfa00'0040U, 0xe080'0080U, 0xe28f'50dcU, 0xe12f'ff35U,
        0xe209'6003U, 0xe08f'f106U, 0xe320'f000U, 0xea00'0002U, 0xea00'0002U, 0xea00'0002U, 0xea00'0002U, 0xe280'0001U,
        0xe280'0002U, 0xe280'0004U, 0xe080'0080U, 0xe28f'7008U, 0xe584'7000U, 0xe594'f000U, 0xe3a0'0000U, 0xe28f'700cU,
        0xe584'7008U, 0xe3a0'6002U, 0xe794'f106U, 0xe3a0'0000U, 0xe1a0'e00fU, 0xe59f'f094U, 0xe280'0007U, 0xe28f'50c5U,
        0xe1a0'e00fU, 0xe12f'ff15U, 0xe280'000bU, 0xee1d'8f70U, 0xee07'8fbaU, 0xe080'0aa8U, 0xe319'0001U, 0x0b00'0012U,
        0x1b00'000dU, 0xe28f'700cU, 0xe92d'008eU, 0xe1b0'ce89U, 0x48bd'800eU, 0xe8bd'008eU, 0xe28f'501cU, 0xe319'0002U,
        0x112f'ff35U, 0xe1b0'c0a9U, 0x259f'f044U, 0xe280'000dU, 0xe259'9001U, 0x1aff'ffcbU, 0xef00'0000U, 0xe220'0055U,
        0xe12f'ff1eU, 0xe280'0031U, 0xe1a0'f00eU, 0xe280'0c07U, 0xe319'0002U, 0x112f'ff1eU, 0x01a0'f00eU, 0xe92d'4070U,
        0xe3a0'4000U, 0xe280'0c02U, 0xebff'fff3U, 0xe8bd'8070U, 0x0010'00e4U, 0x0010'00d0U, 0x2409'b510U, 0xf000'1900U,
        0xf000'f810U, 0xf7ff'f81bU, 0x4c0e'efdaU, 0x464b'47a0U, 0xd400'079bU, 0xa402'2005U, 0x46a7'3401U, 0x46c0'2000U,
        0x0043'bd10U, 0x4770'18c0U, 0xe001'3003U, 0x46c0'2000U, 0x46c0'4778U, 0xe280'0090U, 0xe12f'ff1eU, 0x3011'46f4U,
        0x46f7'46e6U, 0x0010'0143U,
    });
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        for (auto* each : {&machine, &reference}) {
            Random random{seed};
            Thread thread{0, 0, 0};
            thread.registers.mode = ravenemu::arm::mode::user;
            thread.registers.r[loop_register] = 1U + random.below(400);
            thread.registers.r[13] = RecompiledMachine::data + 2 * page_size;
            thread.local_storage = RecompiledMachine::data;
            thread.pc = RecompiledMachine::code;
            each->write_code(program);
            each->space.write_bytes(RecompiledMachine::data, std::vector<std::uint8_t>(RecompiledMachine::data_size));
            each->start(thread);
            while (each->run(1U + random.below(3000))) {}
        }
        const auto difference = compare(reference, machine, true);
        check(difference.empty() && machine.fault.empty() && machine.stopped, "sauts : " + difference + machine.fault);
        Thread after{0, 0, 0};
        machine.processor.store(after);
        check(after.registers.r[loop_register] == 0 && after.registers.r[13] == RecompiledMachine::data + 2 * page_size, "tous les tours faits");
    }
}

// Durée d'une instruction, pour information : un calcul entier avec des accès à la
// mémoire, un autre en flottant.
void measure(RecompiledMachine& machine, const char* name) {
    constexpr std::array<std::uint32_t, 13> program{
        0xe5b1'2004U,  // ldr r2, [r1, #4]!
        0xe082'00e0U,  // add r0, r2, r0, ror #1
        0xe020'0002U,  // eor r0, r0, r2
        0xe581'0000U,  // str r0, [r1]
        0xe201'1ffeU,  // and r1, r1, #0x3f8
        0xe081'100aU,  // add r1, r1, r10
        0xed91'0a01U,  // flds s0, [r1, #4]
        0xee00'0a20U,  // fmacs s0, s0, s1
        0xee30'1a01U,  // fadds s2, s0, s2
        0xed81'1a02U,  // fsts s2, [r1, #8]
        0xe259'9001U,  // subs r9, r9, #1
        0x1aff'fff3U,  // bne, au début
        stop,
    };
    machine.write_code(program);
    Thread thread{0, 0, 0};
    thread.registers.mode = ravenemu::arm::mode::user;
    thread.registers.r[1] = thread.registers.r[base_register] = RecompiledMachine::data;
    thread.registers.r[loop_register] = 1'000'000;
    thread.floats.set_control(0x0300'0000U);
    thread.pc = RecompiledMachine::code;
    machine.start(thread);
    const auto begin = std::chrono::steady_clock::now();
    while (machine.run(20'000)) {}
    const std::chrono::duration<double, std::nano> duration = std::chrono::steady_clock::now() - begin;
    std::printf("%s : %.2f ns par instruction\n", name, duration.count() / static_cast<double>(machine.executed));
}

} // namespace

// Avec deux nombres : le premier programme, et combien.
int main(int count, char** arguments) {
    generated_code();
    changing_code();
    RecompiledMachine interpreter{false};
    RecompiledMachine recompiled{true};
    jumps(recompiled, interpreter);
    if (!recompiled.recompiles()) {
        std::puts("Cet hôte n'exécute pas de code ARM64 : rien à comparer.");
        return 0;
    }
    const auto first = count > 1 ? std::strtoull(arguments[1], nullptr, 10) : 1ULL;
    const auto programs = count > 2 ? std::strtoull(arguments[2], nullptr, 10) : 6000ULL;
    Comparison comparison{interpreter, recompiled};
    for (auto seed = first; seed < first + programs; ++seed) comparison.run(seed);
    measure(interpreter, "Interpréteur");
    measure(recompiled, "Recompilateur");
    return 0;
}
