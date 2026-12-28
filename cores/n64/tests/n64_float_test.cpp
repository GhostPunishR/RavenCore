#include "check.hpp"
#include "test_program.hpp"

#include <bit>
#include <cmath>
#include <exception>
#include <iostream>
#include <limits>

// Le coprocesseur flottant : arrondis, causes d'exception et registres.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
namespace floating = ravenemu::floating;
using floating::Rounding;
using ravenemu::testing::check;

constexpr unsigned single = 16;
constexpr unsigned wide = 17;
constexpr unsigned word = 20;
constexpr unsigned long_word = 21;

constexpr std::uint32_t inexact = 0x1000;
constexpr std::uint32_t underflow = 0x2000;
constexpr std::uint32_t overflow = 0x4000;
constexpr std::uint32_t division_by_zero = 0x8000;
constexpr std::uint32_t invalid = 0x10000;
constexpr std::uint32_t unimplemented = 0x20000;
constexpr std::uint32_t causes = 0x3F000;
constexpr std::uint32_t flush = 0x01000000;

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

void every_rounding_mode_is_exact() {
    const float third = 1.0F / 3.0F; // arrondi au plus près : au-dessus du tiers
    check(floating::divide(1.0F, 3.0F, Rounding::nearest).value == third, "1/3 au plus près");
    const float below = std::nextafter(third, 0.0F);
    check(floating::divide(1.0F, 3.0F, Rounding::toward_zero).value == below, "1/3 vers zéro");
    check(floating::divide(1.0F, 3.0F, Rounding::up).value == third, "1/3 vers le haut");
    check(floating::divide(1.0F, 3.0F, Rounding::down).value == below, "1/3 vers le bas");
    check(floating::divide(-1.0F, 3.0F, Rounding::up).value == -below, "-1/3 vers le haut");
    check(floating::divide(-1.0F, 3.0F, Rounding::down).value == -third, "-1/3 vers le bas");
    check(floating::divide(1.0F, 3.0F, Rounding::nearest).inexact, "1/3 est inexact");
    check(!floating::divide(3.0F, 4.0F, Rounding::nearest).inexact, "3/4 est exact");

    // Un terme minuscule ne change que les arrondis dirigés.
    check(floating::add(1.0, 0x1p-200, Rounding::nearest).value == 1.0, "1 + 2^-200 au plus près");
    check(floating::add(1.0, 0x1p-200, Rounding::up).value == std::nextafter(1.0, 2.0), "1 + 2^-200 vers le haut");
    check(floating::square_root(2.0, Rounding::up).value > floating::square_root(2.0, Rounding::down).value, "racine de 2");
    check(floating::square_root(4.0, Rounding::up).value == 2.0 && !floating::square_root(4.0, Rounding::up).inexact, "racine de 4");

    constexpr float largest = std::numeric_limits<float>::max();
    check(std::isinf(floating::multiply(largest, 2.0F, Rounding::nearest).value), "débordement au plus près : l'infini");
    check(floating::multiply(largest, 2.0F, Rounding::toward_zero).value == largest, "vers zéro : le plus grand nombre");
    check(floating::multiply(0x1p-1000, 0x1p-1000, Rounding::up).inexact, "un produit qui disparaît reste inexact");
}

// Un arrondi vers l'intérieur ne déborde que si le résultat exact atteint la
// puissance de deux qui suit le plus grand nombre.
template <class F>
void edge_of_the_format(F beyond_largest_ulps) {
    constexpr F largest = std::numeric_limits<F>::max();
    const F half_ulp = beyond_largest_ulps / F{2};
    check(std::isinf(floating::add(largest, half_ulp, Rounding::nearest).value), "au milieu : l'infini au plus près");
    auto result = floating::add(largest, half_ulp, Rounding::toward_zero);
    check(result.value == largest && result.inexact && !result.overflow, "somme juste au-delà du plus grand nombre");
    result = floating::add(largest, beyond_largest_ulps, Rounding::toward_zero);
    check(result.value == largest && result.overflow, "somme égale à la puissance de deux suivante");
    result = floating::add(-half_ulp - beyond_largest_ulps, largest, Rounding::toward_zero);
    check(result.value == largest - F{2} * beyond_largest_ulps, "différence près du plus grand nombre");
    const F below_one = std::nextafter(F{1}, F{0});
    check(floating::divide(largest, below_one, Rounding::toward_zero).overflow, "quotient égal à la puissance de deux suivante");
    const F above_one = std::nextafter(F{1}, F{2});
    const F below_largest = std::nextafter(largest, F{0});
    result = floating::multiply(below_largest, above_one, Rounding::down);
    check(result.value == largest && result.inexact && !result.overflow, "produit juste au-delà du plus grand nombre");
    check(floating::multiply(largest, above_one, Rounding::down).overflow, "produit au-delà de la puissance de deux suivante");
}

struct FloatBench : Bench {
    // Exécute une opération sur f2 et f4, résultat dans f6. Rend FCSR.
    std::uint32_t operate(unsigned format, unsigned function, std::uint64_t a, std::uint64_t b, std::uint32_t control = 0) {
        cpu.system().write(SystemControl::status, 0x34000000);
        cpu.floats().write_double(2, a);
        cpu.floats().write_double(4, b);
        cpu.floats().write_double(6, 0x5555555555555555ULL);
        check(cpu.floats().write_control(31, control), "réglage de FCSR");
        run({mips::cop1(format, function, 6, 2, 4)});
        return cpu.floats().read_control(31);
    }
    [[nodiscard]] std::uint64_t result() { return cpu.floats().read_double(6); }
    [[nodiscard]] bool trapped() { return (system(SystemControl::status) & SystemControl::exception_level) != 0; }
};

void operations_report_their_causes() {
    FloatBench bench;
    auto control = bench.operate(single, 0, bits(1.5F), bits(2.25F));
    check(bench.result() == bits(3.75F) && (control & causes) == 0, "ADD.S exact, moitié haute à zéro");

    control = bench.operate(single, 3, bits(1.0F), bits(3.0F));
    check((control & causes) == inexact && (control & 4U) != 0, "DIV.S inexact : cause et drapeau");
    control = bench.operate(single, 3, bits(1.0F), bits(0.0F));
    check((control & causes) == division_by_zero && bench.result() == bits(INFINITY), "division par zéro");
    control = bench.operate(single, 3, bits(0.0F), bits(0.0F));
    check((control & causes) == invalid && bench.result() == 0x7FBFFFFF, "0/0 : NaN du VR4300");
    control = bench.operate(wide, 3, 0, 0);
    check((control & causes) == invalid && bench.result() == 0x7FF7FFFFFFFFFFFFULL, "0/0 en double");

    control = bench.operate(single, 3, bits(1.0F), bits(0.0F), division_by_zero >> 5U);
    check(bench.trapped() && bench.result() == 0x5555555555555555ULL, "cause permise : exception, sans résultat");
    check((control & (division_by_zero >> 10U)) == 0, "ni drapeau");
}

void subnormal_numbers_are_refused_or_flushed() {
    FloatBench bench;
    auto control = bench.operate(single, 0, 1, bits(1.0F));
    check((control & causes) == unimplemented && bench.trapped(), "opérande dénormalisé : opération non réalisée");
    control = bench.operate(single, 0, 0x7FC00000, bits(1.0F));
    check((control & causes) == unimplemented, "NaN signalant de MIPS : aussi");
    control = bench.operate(single, 0, 0x7F800001, bits(1.0F));
    check((control & causes) == invalid && !bench.trapped() && bench.result() == 0x7FBFFFFF, "NaN silencieux : résultat NaN");

    constexpr std::uint32_t smallest = 0x00800000;
    control = bench.operate(single, 2, smallest, bits(0.5F));
    check((control & causes) == unimplemented && bench.trapped(), "résultat dénormalisé : non réalisé");
    control = bench.operate(single, 2, smallest, bits(0.5F), flush);
    check((control & causes) == (underflow | inexact) && bench.result() == 0, "avec vidage : zéro");
    static_cast<void>(bench.operate(single, 2, smallest, bits(0.5F), flush | 2U));
    check(bench.result() == smallest, "vers le haut : le plus petit nombre normal");
    static_cast<void>(bench.operate(single, 2, smallest, bits(-0.5F), flush | 3U));
    check(bench.result() == (0x80000000U | smallest), "vers le bas, négatif");
}

void conversions_round_and_have_limits() {
    FloatBench bench;
    static_cast<void>(bench.operate(single, 0x24, bits(2.5F), 0));
    check(bench.result() == 2, "CVT.W arrondit au pair");
    static_cast<void>(bench.operate(single, 0x0E, bits(-2.5F), 0));
    check(bench.result() == 0xFFFFFFFEULL, "CEIL.W");
    static_cast<void>(bench.operate(single, 0x0F, bits(-2.5F), 0));
    check(bench.result() == 0xFFFFFFFDULL, "FLOOR.W");
    check((bench.operate(single, 0x24, bits(2147483648.0F), 0) & causes) == unimplemented, "CVT.W hors limites");
    check((bench.operate(wide, 0x25, std::bit_cast<std::uint64_t>(0x1p53), 0) & causes) == unimplemented, "CVT.L au-delà de 53 bits");
    static_cast<void>(bench.operate(wide, 0x25, std::bit_cast<std::uint64_t>(-0x1p52), 0));
    check(bench.result() == static_cast<std::uint64_t>(-(std::int64_t{1} << 52U)), "CVT.L négatif");
    static_cast<void>(bench.operate(word, 0x20, 0xFFFFFFFFULL, 0));
    check(bench.result() == bits(-1.0F), "CVT.S.W");
    check((bench.operate(long_word, 0x21, std::uint64_t{1} << 55U, 0) & causes) == unimplemented, "CVT.D.L au-delà de 55 bits");
    check((bench.operate(wide, 0x20, std::bit_cast<std::uint64_t>(1e300), 0) & causes) == (overflow | inexact), "CVT.S.D qui déborde");
}

void comparisons_set_the_condition() {
    FloatBench bench;
    const auto met = [&](unsigned function, std::uint32_t a, std::uint32_t b) {
        return (bench.operate(single, function, a, b) & FloatUnit::condition) != 0;
    };
    constexpr std::uint32_t quiet_nan = 0x7FBFFFFF;
    check(met(0x32, bits(1.0F), bits(1.0F)) && !met(0x32, bits(1.0F), bits(2.0F)), "C.EQ");
    check(met(0x3C, bits(1.0F), bits(2.0F)) && !met(0x3C, bits(2.0F), bits(2.0F)), "C.LT");
    check(met(0x3E, bits(2.0F), bits(2.0F)), "C.LE");
    check(met(0x32, bits(0.0F), bits(-0.0F)), "zéro égale moins zéro");
    check(met(0x31, quiet_nan, bits(1.0F)) && !met(0x32, quiet_nan, quiet_nan), "un NaN n'est comparable à rien");
    check((bench.operate(single, 0x32, quiet_nan, 0) & causes) == 0, "C.EQ accepte un NaN silencieux");
    check((bench.operate(single, 0x3C, quiet_nan, 0) & causes) == invalid, "C.LT non");
}

void half_registers_share_pairs() {
    Bench bench;
    auto& floats = bench.cpu.floats();
    floats.write_double(4, 0x1111111122222222ULL);
    bench.cpu.set_reg(1, 0x30000000);
    bench.cpu.set_reg(2, 0x33333333);
    // MTC0 Status (FR baissé), puis MTC1 dans f5.
    bench.run({mips::mtc0(1, SystemControl::status), 0x44822800});
    check(floats.read_double(4) == 0x3333333322222222ULL, "f5 est la moitié haute de f4");
    check(floats.read_word(5) == 0x33333333 && floats.read_word(4) == 0x22222222, "relecture par moitiés");
    check(floats.read_double(5) == floats.read_double(4), "un double impair désigne sa paire");
}

} // namespace

int main() {
    try {
        every_rounding_mode_is_exact();
    edge_of_the_format(0x1p104F);
    edge_of_the_format(0x1p971);
        operations_report_their_causes();
        subnormal_numbers_are_refused_or_flushed();
        conversions_round_and_have_limits();
        comparisons_set_the_condition();
        half_registers_share_pairs();
    } catch (const std::exception& error) {
        std::cerr << "n64_float_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
