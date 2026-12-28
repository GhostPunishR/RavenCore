#include "cpu/float_unit.hpp"

#include "check.hpp"
#include "ravenemu/state_archive.hpp"

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <utility>

/**
 * L'unité flottante VFP11 : calculs, arrondis, dénormalisés, NaN, comparaisons,
 * conversions, vecteurs et échanges avec les registres et la mémoire.
 * Instructions assemblées par llvm-mc (source en commentaire).
 */
namespace {

using namespace ravenemu;
using ravenemu::testing::check;

constexpr std::uint32_t invalid = 1U << 0U;
constexpr std::uint32_t division_by_zero = 1U << 1U;
constexpr std::uint32_t overflow = 1U << 2U;
constexpr std::uint32_t underflow = 1U << 3U;
constexpr std::uint32_t inexact = 1U << 4U;
constexpr std::uint32_t input_denormal = 1U << 7U;
constexpr std::uint32_t round_up = 1U << 22U;
constexpr std::uint32_t round_down = 2U << 22U;
constexpr std::uint32_t round_zero = 3U << 22U;

constexpr float infinity = std::numeric_limits<float>::infinity();
constexpr float smallest = std::numeric_limits<float>::min();

struct Memory {
    std::map<std::uint32_t, std::uint32_t> words;
    std::uint32_t read32(std::uint32_t address) { return words[address]; }
    void write32(std::uint32_t address, std::uint32_t value) { words[address] = value; }
};

struct FloatBench {
    n3ds::FloatUnit unit;
    arm::Registers regs;
    Memory memory;

    bool run(std::uint32_t opcode) { return unit.execute(opcode, regs, memory); }
    void single(unsigned index, float value) { unit.set_word(index, std::bit_cast<std::uint32_t>(value)); }
    [[nodiscard]] float single(unsigned index) const { return std::bit_cast<float>(unit.word(index)); }
    void wide(unsigned index, double value) {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        unit.set_word(index * 2U, static_cast<std::uint32_t>(bits));
        unit.set_word(index * 2U + 1U, static_cast<std::uint32_t>(bits >> 32U));
    }
    [[nodiscard]] double wide(unsigned index) const {
        return std::bit_cast<double>(std::uint64_t{unit.word(index * 2U + 1U)} << 32U | unit.word(index * 2U));
    }
    // s0 = s0 <op> (s1, s2), avec un FPSCR neuf. Rend les drapeaux cumulés.
    std::uint32_t operate(std::uint32_t opcode, float a, float b, std::uint32_t control = 0, float destination = 0.0F) {
        single(0, destination);
        return operate_words(opcode, std::bit_cast<std::uint32_t>(a), std::bit_cast<std::uint32_t>(b), control);
    }
    // Les mêmes opérandes par leurs bits. Un NaN signalant s'écrit ainsi : MSVC le
    // rend silencieux quand il en fait une constante `float`.
    std::uint32_t operate_words(std::uint32_t opcode, std::uint32_t a, std::uint32_t b, std::uint32_t control = 0) {
        unit.set_control(control);
        unit.set_word(1, a);
        unit.set_word(2, b);
        check(run(opcode), "instruction refusée");
        return unit.control() & 0x9fU;
    }
};

constexpr std::uint32_t multiply = 0xee200a81U;  // vmul.f32 s0, s1, s2
constexpr std::uint32_t add = 0xee300a81U;       // vadd.f32 s0, s1, s2
constexpr std::uint32_t subtract = 0xee300ac1U;  // vsub.f32 s0, s1, s2
constexpr std::uint32_t divide = 0xee800a81U;    // vdiv.f32 s0, s1, s2

void arithmetic_test() {
    FloatBench f;
    const auto result = [&f](std::uint32_t opcode) {
        f.operate(opcode, 3.0F, 5.0F, 0, 2.0F);
        return f.single(0);
    };
    check(result(0xee000a81U) == 17.0F, "FMACS : Fd + Fn·Fm");       // vmla.f32 s0, s1, s2
    check(result(0xee000ac1U) == -13.0F, "FNMACS : Fd - Fn·Fm");     // vmls.f32 s0, s1, s2
    check(result(0xee100a81U) == 13.0F, "FMSCS : Fn·Fm - Fd");       // vnmls.f32 s0, s1, s2
    check(result(0xee100ac1U) == -17.0F, "FNMSCS : -Fn·Fm - Fd");    // vnmla.f32 s0, s1, s2
    check(result(multiply) == 15.0F && result(0xee200ac1U) == -15.0F, "FMULS et FNMULS");
    check(result(add) == 8.0F && result(subtract) == -2.0F && result(divide) == 0.6F, "FADDS, FSUBS, FDIVS");
    check(result(0xeeb00a60U) == 3.0F && result(0xeeb10a60U) == -3.0F, "FCPYS et FNEGS");
    f.operate(0xeeb00ae0U, -0.0F, 0.0F);  // vabs.f32 s0, s1
    check(f.unit.word(0) == 0, "FABSS efface le signe de -0");
    check(f.operate(0xeeb10ae0U, 9.0F, 0.0F) == 0 && f.single(0) == 3.0F, "FSQRTS");
    // Le produit s'arrondit avant l'addition : ce n'est pas une opération fusionnée.
    f.operate(0xee100a81U, 1.0F + 0x1p-12F, 1.0F + 0x1p-12F, 0, 1.0F + 0x1p-11F);
    check(f.single(0) == 0.0F, "FMSCS arrondit deux fois");

    f.wide(1, 1.0);
    f.wide(2, 3.0);
    check(f.run(0xee810b02U) && f.wide(0) == 1.0 / 3.0, "FDIVD");  // vdiv.f64 d0, d1, d2
    f.wide(1, 2.25);
    check(f.run(0xeeb10bc1U) && f.wide(0) == 1.5, "FSQRTD");  // vsqrt.f64 d0, d1
}

void rounding_test() {
    FloatBench f;
    const float third = 1.0F / 3.0F;  // au-dessus du tiers
    const float below = std::bit_cast<float>(std::bit_cast<std::uint32_t>(third) - 1U);
    check(f.operate(divide, 1.0F, 3.0F) == inexact && f.single(0) == third, "au plus près");
    f.operate(divide, 1.0F, 3.0F, round_zero);
    check(f.single(0) == below, "vers zéro");
    f.operate(divide, 1.0F, 3.0F, round_up);
    check(f.single(0) == third, "vers le haut");
    f.operate(divide, -1.0F, 3.0F, round_down);
    check(f.single(0) == -third, "vers le bas");
    check(f.operate(multiply, 0x1p100F, 0x1p100F) == (overflow | inexact) && f.single(0) == infinity, "débordement");
    check(f.operate(divide, -1.0F, 0.0F) == division_by_zero && f.single(0) == -infinity, "division par zéro");
    check(f.operate(divide, infinity, 0.0F) == 0 && f.single(0) == infinity, "infini divisé par zéro : exact");
}

void denormal_test() {
    FloatBench f;
    constexpr auto flush = n3ds::FloatUnit::flush_to_zero;
    const float tiny = smallest / 2.0F;
    check(f.operate(add, tiny, 0.0F) == 0 && f.single(0) == tiny, "dénormalisé exact, sans drapeau");
    check(f.operate(add, -tiny, 0.0F, flush) == input_denormal && f.single(0) == 0.0F, "opérande ramené à zéro");
    check(f.operate(multiply, smallest, -0.5F, flush) == underflow && f.unit.word(0) == 0x8000'0000U,
          "résultat ramené à zéro, signe gardé");
    check(f.operate(multiply, smallest, 1.0F / 3.0F) == (underflow | inexact), "dénormalisé inexact");
    // Minuscule avant l'arrondi, normal après.
    const float below_one = 1.0F - 0x1p-24F;
    check(f.operate(multiply, smallest, below_one) == (underflow | inexact) && f.single(0) == smallest,
          "arrondi au plus petit nombre normal");
    check(f.operate(multiply, smallest, below_one, flush) == underflow && f.unit.word(0) == 0, "jugé avant l'arrondi");
}

void not_a_number_test() {
    FloatBench f;
    constexpr auto default_nan = n3ds::FloatUnit::default_nan;
    constexpr std::uint32_t one = 0x3f80'0000U;
    constexpr std::uint32_t quiet = 0xffc1'2345U;
    constexpr std::uint32_t signalling = 0x7f80'0001U;
    check(f.operate_words(add, one, quiet) == 0 && f.unit.word(0) == 0xffc1'2345U, "un NaN silencieux se transmet");
    check(f.operate_words(add, quiet, signalling) == invalid && f.unit.word(0) == 0x7fc0'0001U, "le signalant passe avant");
    check(f.operate_words(subtract, one, quiet, default_nan) == 0 && f.unit.word(0) == 0x7fc0'0000U, "NaN par défaut");
    f.operate_words(subtract, one, quiet);
    check(f.unit.word(0) == 0xffc1'2345U, "un NaN soustrait garde son signe");
    check(f.operate(subtract, infinity, infinity) == invalid && f.unit.word(0) == 0x7fc0'0000U, "infini moins infini");
    check(f.operate(multiply, 0.0F, infinity) == invalid && f.operate(divide, 0.0F, 0.0F) == invalid, "0 × infini, 0 / 0");
    check(f.operate(0xeeb10ae0U, -1.0F, 0.0F) == invalid, "racine d'un nombre négatif");
}

void compare_test() {
    FloatBench f;
    // vcmp.f32 s0, s1, puis vmrs APSR_nzcv, fpscr
    const auto flags = [&f](float left, float right, std::uint32_t opcode = 0xeeb40a60U) {
        f.operate(opcode, right, 0.0F, 0, left);
        check(f.run(0xeef1fa10U), "FMSTAT");
        return f.regs.cpsr() >> 28U;
    };
    check(flags(1.0F, 2.0F) == 0x8 && flags(2.0F, 1.0F) == 0x2 && flags(0.0F, -0.0F) == 0x6, "plus petit, plus grand, égal");
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    check(flags(nan, 1.0F) == 0x3 && (f.unit.control() & invalid) == 0, "FCMPS : non ordonnés, sans erreur");
    check(flags(nan, 1.0F, 0xeeb40ae0U) == 0x3 && (f.unit.control() & invalid) != 0, "FCMPES signale tout NaN");
    check(flags(-1.0F, 5.0F, 0xeeb50ac0U) == 0x8, "FCMPEZS compare à zéro");
}

void conversion_test() {
    FloatBench f;
    const auto to_integer = [&f](std::uint32_t opcode, float value, std::uint32_t control = 0) {
        const auto flags = f.operate(opcode, value, 0.0F, control);
        return std::pair{f.unit.word(0), flags};
    };
    using Converted = std::pair<std::uint32_t, std::uint32_t>;
    constexpr std::uint32_t rounded = 0xeebd0a60U;         // vcvtr.s32.f32 s0, s1
    constexpr std::uint32_t truncated = 0xeebd0ae0U;       // vcvt.s32.f32 s0, s1
    constexpr std::uint32_t truncated_natural = 0xeebc0ae0U;  // vcvt.u32.f32 s0, s1
    check(to_integer(rounded, 2.5F) == Converted{2, inexact}, "FTOSIS : au pair le plus proche");
    check(to_integer(rounded, 2.5F, round_up) == Converted{3, inexact}, "FTOSIS suit l'arrondi du FPSCR");
    check(to_integer(truncated, -2.5F) == Converted{0xffff'fffeU, inexact}, "FTOSIZS tronque");
    check(to_integer(truncated, 3e9F) == Converted{0x7fff'ffffU, invalid}, "FTOSIZS borné");
    check(to_integer(truncated_natural, -1.0F) == Converted{0, invalid}, "FTOUIZS borné à zéro");
    check(to_integer(truncated_natural, 3e9F) == Converted{3'000'000'000U, 0}, "FTOUIZS sur 32 bits");
    check(to_integer(truncated, std::numeric_limits<float>::quiet_NaN()) == Converted{0, invalid}, "NaN : zéro");

    f.unit.set_control(0);
    f.unit.set_word(1, 0xffff'ffffU);
    f.unit.set_word(3, 0xffff'ffffU);
    check(f.run(0xeeb80ae0U) && f.single(0) == -1.0F, "FSITOS");                                  // vcvt.f32.s32 s0, s1
    check(f.run(0xeeb80a60U) && f.single(0) == 4294967296.0F, "FUITOS arrondi");                  // vcvt.f32.u32 s0, s1
    check(f.run(0xeeb80b61U) && f.wide(0) == 4294967295.0, "FUITOD exact");                       // vcvt.f64.u32 d0, s3
    f.wide(1, -7.75);
    check(f.run(0xeebd0bc1U) && f.unit.word(0) == 0xffff'fff9U, "FTOSIZD");                       // vcvt.s32.f64 s0, d1
    f.wide(1, 1.0 + 0x1p-30);
    check(f.run(0xeeb70bc1U) && f.single(0) == 1.0F, "FCVTSD arrondit");                          // vcvt.f32.f64 s0, d1
    f.single(1, 0.1F);
    check(f.run(0xeeb71ae0U) && f.wide(1) == static_cast<double>(0.1F), "FCVTDS exact");          // vcvt.f64.f32 d1, s1
    f.unit.set_word(1, 0xff80'0001U);
    f.run(0xeeb71ae0U);
    check(f.unit.word(3) == 0xfff8'0000U && f.unit.word(2) == 0x2000'0000U, "un NaN garde signe et fraction");
}

void vector_test() {
    FloatBench f;
    constexpr auto length = [](std::uint32_t count) { return (count - 1U) << 16U; };
    constexpr std::uint32_t stride_two = 3U << 20U;
    const auto fill = [&f](std::uint32_t control) {
        for (unsigned index = 0; index < 32; ++index) f.single(index, static_cast<float>(index));
        f.unit.set_control(control);
    };
    fill(length(4));
    f.run(0xee387a0cU);  // vadd.f32 s14, s16, s24
    check(f.single(14) == 40.0F && f.single(15) == 42.0F && f.single(8) == 44.0F && f.single(9) == 46.0F && f.single(10) == 10.0F,
          "vecteur de quatre, retour au début de la banque");
    fill(length(3) | stride_two);
    f.run(0xee287a01U);  // vmul.f32 s14, s16, s2
    check(f.single(14) == 32.0F && f.single(8) == 36.0F && f.single(10) == 40.0F && f.single(15) == 15.0F,
          "pas de deux, second opérande scalaire");
    fill(length(8));
    f.run(0xee380a0cU);  // vadd.f32 s0, s16, s24
    check(f.single(0) == 40.0F && f.single(1) == 1.0F, "destination en première banque : un seul calcul");
    fill(length(2));
    f.run(0xeeb17a48U);  // vneg.f32 s14, s16
    check(f.single(14) == -16.0F && f.single(15) == -17.0F && f.single(8) == 8.0F, "opération à un opérande");
    f.unit.set_control(length(2));
    for (unsigned index = 0; index < 16; ++index) f.wide(index, index);
    f.run(0xee387b0cU);  // vadd.f64 d7, d8, d12
    check(f.wide(7) == 20.0 && f.wide(4) == 22.0 && f.wide(5) == 5.0, "banques de quatre doubles");
}

void transfer_test() {
    FloatBench f;
    for (std::uint32_t index = 0; index < 8; ++index) f.memory.words[0x1000 + index * 4] = 0x100 + index;
    f.regs.r[0] = 0x1000;
    check(f.run(0xecf00a04U) && f.unit.word(1) == 0x100 && f.unit.word(4) == 0x103 && f.regs.r[0] == 0x1010, "FLDMIAS avec réécriture");
    check(f.run(0xed501a02U) && f.unit.word(3) == 0x102, "FLDS à un décalage négatif");  // vldr s3, [r0, #-8]
    f.regs.r[0] = 0x2010;
    check(f.run(0xed201b04U) && f.regs.r[0] == 0x2000 && f.memory.words[0x2000] == f.unit.word(2) &&
              f.memory.words[0x200c] == f.unit.word(5),
          "FSTMDBD");  // vstmdb r0!, {d1, d2}
    check(f.run(0xecb01b05U) && f.regs.r[0] == 0x2014, "FLDMIAX : un mot de plus");  // fldmiax r0!, {d1, d2}
    f.regs.r[15] = 0x3000;
    f.unit.set_word(31, 0xabcdU);
    check(f.run(0xedcffa01U) && f.memory.words[0x3004] == 0xabcdU, "FSTS relatif à PC");  // vstr s31, [pc, #4]

    f.regs.r[1] = 0x1111;
    f.regs.r[2] = 0x2222;
    check(f.run(0xec421a32U) && f.unit.word(5) == 0x1111 && f.unit.word(6) == 0x2222, "FMSRR");  // vmov s5, s6, r1, r2
    check(f.run(0xee231b10U) && f.unit.word(7) == 0x1111, "FMDHR");                              // vmov.32 d3[1], r1
    check(f.run(0xec521b13U) && f.regs.r[1] == 0x2222 && f.regs.r[2] == 0x1111, "FMRRD");        // vmov r1, r2, d3
    check(f.run(0xee131a90U) && f.regs.r[1] == 0x1111, "FMRS");                                  // vmov r1, s7
}

void system_register_test() {
    FloatBench f;
    f.regs.r[0] = 0xffff'ffffU;
    check(f.run(0xeee10a10U) && f.run(0xeef11a10U) && f.regs.r[1] == 0xf3f7'9f9fU, "FPSCR : les bits réservés restent nuls");
    check(f.run(0xeef01a10U) && f.regs.r[1] == 0x4101'20b4U, "FPSID d'un ARM11 MPCore");
    // vmsr fpexc, r0 ; opérations 1001 et 1010 ; suite qui dépasse s31 ; suite vide.
    for (const auto opcode : {0xeee80a10U, 0xee900a01U, 0xeea00a01U, 0xecf0fa02U, 0xecf00a00U})
        check(!f.run(opcode), "instruction absente de la VFP11");
}

void state_test() {
    FloatBench f;
    f.unit.set_word(31, 0x1234'5678U);
    f.unit.set_control(round_zero | inexact);
    detail::BinaryWriter bytes;
    state::Writer writer{bytes};
    f.unit.serialize(writer);
    const auto saved = std::move(bytes).take();
    detail::BinaryReader input{saved};
    state::Reader reader{input};
    n3ds::FloatUnit restored;
    restored.serialize(reader);
    check(restored.word(31) == 0x1234'5678U && restored.control() == (round_zero | inexact), "état rétabli");
}

} // namespace

int main() {
    arithmetic_test();
    rounding_test();
    denormal_test();
    not_a_number_test();
    compare_test();
    conversion_test();
    vector_test();
    transfer_test();
    system_register_test();
    state_test();
    return 0;
}
