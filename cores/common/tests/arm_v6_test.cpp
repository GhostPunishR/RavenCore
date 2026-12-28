#include "arm_fixture.hpp"

#include "ravenemu/state_archive.hpp"

#include <cstdint>
#include <utility>

/**
 * CPU ARM commun, ARMv6K (ARM11 MPCore) : ce que cette architecture ajoute à
 * l'ARMv5TE. Programmes assemblés par llvm-mc (source en commentaire) ; valeurs
 * attendues calculées d'après le manuel de référence de l'architecture ARM.
 */
namespace {

using namespace ravenemu::arm;
using namespace ravenemu::arm::testing;
using Arm11 = Fixture<Architecture::armv6k>;

constexpr std::uint32_t left = 0x7fff'80feU;
constexpr std::uint32_t right = 0x0001'ff02U;
constexpr std::uint32_t loop = 0xeaff'fffeU;  // b .

constexpr std::uint32_t ge(std::uint32_t psr) { return (psr >> 16U) & 15U; }
constexpr bool saturated(std::uint32_t psr) { return (psr & psr::sticky_overflow) != 0; }

// r0 et r1 portent les deux opérandes de tous les programmes.
void prepare(Arm11& f) {
    f.cpu.regs.r[0] = left;
    f.cpu.regs.r[1] = right;
}

void parallel_test() {
    Arm11 f;
    prepare(f);
    f.cpu.regs.r[12] = 0x0006'0000U;
    f.arm({
        0xe6102f11U,  // sadd16 r2, r0, r1
        0xe10f3000U,  // mrs r3, cpsr
        0xe6504ff1U,  // usub8 r4, r0, r1
        0xe6805fb1U,  // sel r5, r0, r1
        0xe6206f91U,  // qadd8 r6, r0, r1
        0xe6707f11U,  // uhadd16 r7, r0, r1
        0xe6508f51U,  // usubaddx r8, r0, r1
        0xe10f9000U,  // mrs r9, cpsr
        0xe630af31U,  // shaddsubx r10, r0, r1
        0xe660bf71U,  // uqsub16 r11, r0, r1
        0xe124f00cU,  // msr cpsr_s, r12
        0xe680cfb1U,  // sel r12, r0, r1
        loop,
    });
    f.run();
    check(f.r(2) == 0x8000'8000U && ge(f.r(3)) == 0xcU, "SADD16 : deux sommes, GE d'après le signe exact");
    check(f.r(4) == 0x7ffe'81fcU && f.r(5) == 0x7fff'fffeU, "USUB8 règle GE par octet, SEL le suit");
    check(f.r(6) == 0x7f00'8000U, "QADD8 : bornes à -128 et 127");
    check(f.r(7) == 0x4000'c000U, "UHADD16 : moitié de la somme, retenue comprise");
    check(f.r(8) == 0x80fd'80ffU && ge(f.r(9)) == 0, "USUBADDX : moitiés de Rm croisées");
    check(f.r(10) == 0x3f80'c07eU, "SHADDSUBX : moitié signée");
    check(f.r(11) == 0x7ffe'0000U, "UQSUB16 : borné à 0");
    check(f.r(12) == 0x00ff'8002U, "MSR écrit GE");
}

void extend_test() {
    Arm11 f;
    prepare(f);
    f.arm({
        0xe6af2470U,  // sxtb r2, r0, ror #8
        0xe6ff3870U,  // uxth r3, r0, ror #16
        0xe6b14070U,  // sxtah r4, r1, r0
        0xe6c15470U,  // uxtab16 r5, r1, r0, ror #8
        0xe68f6070U,  // sxtb16 r6, r0
        0xe6807411U,  // pkhbt r7, r0, r1, lsl #8
        0xe6808051U,  // pkhtb r8, r0, r1, asr #32
        0xe6bf9f30U,  // rev r9, r0
        0xe6bfafb0U,  // rev16 r10, r0
        0xe6ffbfb0U,  // revsh r11, r0
        loop,
    });
    f.run();
    check(f.r(2) == 0xffff'ff80U && f.r(3) == 0x7fffU, "SXTB et UXTH, avec rotation");
    check(f.r(4) == 0x0001'8000U && f.r(5) == 0x0080'ff82U, "SXTAH et UXTAB16 ajoutent Rn");
    check(f.r(6) == 0xffff'fffeU, "SXTB16 : deux octets étendus");
    check(f.r(7) == 0x01ff'80feU && f.r(8) == 0x7fff'0000U, "PKHBT et PKHTB, ASR#0 valant ASR#32");
    check(f.r(9) == 0xfe80'ff7fU && f.r(10) == 0xff7f'fe80U && f.r(11) == 0xffff'fe80U, "REV, REV16, REVSH");
}

void saturate_test() {
    Arm11 f;
    prepare(f);
    f.arm({
        0xe6af2050U,  // ssat r2, #16, r0, asr #32
        0xe6ff3010U,  // usat r3, #31, r0
        0xe10f4000U,  // mrs r4, cpsr
        0xe6a75010U,  // ssat r5, #8, r0
        0xe10f6000U,  // mrs r6, cpsr
        0xe6e87211U,  // usat r7, #8, r1, lsl #4
        0xe6a78f30U,  // ssat16 r8, #8, r0
        0xe6e49f30U,  // usat16 r9, #4, r0
        loop,
    });
    f.run();
    check(f.r(2) == 0 && f.r(3) == left && !saturated(f.r(4)), "valeurs dans les bornes : inchangées, Q aussi");
    check(f.r(5) == 0x7f && saturated(f.r(6)), "SSAT borne et lève Q");
    check(f.r(7) == 0xff, "USAT après décalage");
    check(f.r(8) == 0x007f'ff80U && f.r(9) == 0x000f'0000U, "SSAT16 et USAT16");
}

void multiply_test() {
    Arm11 f;
    prepare(f);
    f.cpu.regs.r[4] = 0x7fff'fff0U;
    f.cpu.regs.r[8] = 0xffff'ffffU;
    f.cpu.regs.r[9] = 1;
    f.cpu.regs.r[12] = 5;
    f.arm({
        0xe702f110U,  // smuad r2, r0, r1
        0xe703c170U,  // smlsdx r3, r0, r1, r12
        0xe10f5000U,  // mrs r5, cpsr
        0xe7064110U,  // smlad r6, r0, r1, r4
        0xe10f7000U,  // mrs r7, cpsr
        0xe75bf038U,  // smmulr r11, r8, r0
        0xe7498130U,  // smlaldx r8, r9, r0, r1
        0xe75a4110U,  // smmla r10, r0, r1, r4
        0xe043c190U,  // umaal r12, r3, r0, r1
        0xe7840110U,  // usada8 r4, r0, r1, r0
        loop,
    });
    f.run();
    check(f.r(2) == 0x007e'83fbU, "SMUAD : somme de deux produits");
    check(!saturated(f.r(5)), "SMLSDX sans débordement");
    check(f.r(6) == 0x807e'83ebU && saturated(f.r(7)), "SMLAD : Q marque le débordement");
    check(f.r(11) == 0, "SMMULR arrondit la moitié haute");
    check(f.r(8) == 0xff80'81fbU && f.r(9) == 1, "SMLALDX : accumulateur de 64 bits");
    check(f.r(10) == 0x8000'ff70U, "SMMLA : moitié haute ajoutée");
    check(f.r(12) == 0x02f8'8406U && f.r(3) == 0xff80, "UMAAL ajoute RdLo et RdHi (0x7E8005, de SMLSDX)");
    check(f.r(4) == 0x7fff'83f6U, "USADA8 : somme des écarts, plus Rn");
}

void exclusive_test() {
    Arm11 f;
    f.cpu.regs.r[0] = data;
    f.cpu.regs.r[3] = 0x1234'5678U;
    f.cpu.regs.r[10] = data + 8;
    f.bus.poke(data + 8, 0x1111'1111U, 4);
    f.bus.poke(data + 12, 0x2222'2222U, 4);
    f.arm({
        0xe1901f9fU,  // ldrex r1, [r0]
        0xe1802f93U,  // strex r2, r3, [r0]
        0xe1804f93U,  // strex r4, r3, [r0]
        0xe1d05f9fU,  // ldrexb r5, [r0]
        0xf57ff01fU,  // clrex
        0xe1c06f93U,  // strexb r6, r3, [r0]
        0xe1f07f9fU,  // ldrexh r7, [r0]
        0xe1e08f93U,  // strexh r8, r3, [r0]
        0xe1ba8f9fU,  // ldrexd r8, r9, [r10]
        0xe1aabf98U,  // strexd r11, r8, r9, [r10]
        0xe190cf9fU,  // ldrex r12, [r0]
        0xe18acf93U,  // strex r12, r3, [r10]
        loop,
    });
    f.run();
    check(f.r(1) == 0xa493'8211U && f.r(2) == 0 && f.word(data) == 0x1234'5678U, "LDREX puis STREX : écrit");
    check(f.r(4) == 1, "un second STREX sans LDREX est refusé");
    check(f.r(5) == 0x78 && f.r(6) == 1, "CLREX annule la réservation");
    check(f.r(7) == 0x5678, "LDREXH");
    check(f.r(8) == 0x1111'1111U && f.r(9) == 0x2222'2222U && f.r(11) == 0, "LDREXD et STREXD");
    check(f.r(12) == 1 && f.word(data + 8) == 0x1111'1111U, "STREX à une autre adresse : refusé, rien d'écrit");

    // Un changement de fil entre LDREX et STREX fait recommencer la boucle.
    f.arm({0xe1901f9fU, 0xe1802f93U, loop});  // ldrex r1, [r0] ; strex r2, r3, [r0] ; b .
    f.cpu.step();
    f.cpu.clear_exclusive();
    f.cpu.step();
    check(f.r(2) == 1, "réservation oubliée au changement de fil");
}

void unaligned_test() {
    Arm11 f;
    f.cpu.regs.r[0] = data;
    f.arm({
        0xe5901001U,  // ldr r1, [r0, #1]
        0xe1d020b1U,  // ldrh r2, [r0, #1]
        0xe1d030f3U,  // ldrsh r3, [r0, #3]
        0xe5801009U,  // str r1, [r0, #9]
        0xe1c010bfU,  // strh r1, [r0, #15]
        loop,
    });
    f.run();
    check(f.r(1) == 0x0da4'9382U && f.r(2) == 0x9382 && f.r(3) == 0x0da4, "lectures non alignées : octets consécutifs");
    check(f.word(data + 9) == 0x0da4'9382U && f.bus.peek(data + 15, 2) == 0x9382, "écritures non alignées");
}

void system_test() {
    Arm11 f;
    f.cpu.regs.switch_mode(mode::user);
    f.cpu.regs.r[14] = thumb_code | 1U;
    f.load_thumb(thumb_code, {
        0xb201U,  // sxth r1, r0
        0xb242U,  // sxtb r2, r0
        0xb283U,  // uxth r3, r0
        0xb2c4U,  // uxtb r4, r0
        0xba05U,  // rev r5, r0
        0xba46U,  // rev16 r6, r0
        0xbac7U,  // revsh r7, r0
        0xb672U,  // cpsid i
        0xe7feU,  // b .
    });
    prepare(f);
    f.arm({
        0xe320f001U,  // yield
        0xf10c0080U,  // cpsid i
        0xf1010000U,  // setend le
        0xe12fff2eU,  // bxj lr
    });
    const auto before = f.cpu.regs.cpsr();
    for (int step = 0; step < 3; ++step) f.cpu.step();
    check(f.cpu.regs.cpsr() == before && f.cpu.pc() == arm_code + 12, "YIELD, CPS et SETEND LE : sans effet en mode utilisateur");
    f.run();
    check(f.cpu.regs.thumb && f.cpu.pc() == thumb_code + 16, "BXJ se comporte comme BX");
    check(f.r(1) == 0xffff'80feU && f.r(2) == 0xffff'fffeU && f.r(3) == 0x80fe && f.r(4) == 0xfe, "extensions Thumb");
    check(f.r(5) == 0xfe80'ff7fU && f.r(6) == 0xff7f'fe80U && f.r(7) == 0xffff'fe80U, "octets renversés en Thumb");

    Arm11 big_endian;
    big_endian.arm({0xf1010200U});  // setend be
    big_endian.cpu.step();
    check(big_endian.cpu.regs.mode == mode::undefined, "SETEND BE refusé");
}

// Sans hôte pour les prendre, une instruction indéfinie ou de la VFP suit le
// vecteur ; la réservation et GE font partie de l'état.
void state_test() {
    Arm11 f;
    f.arm({0xee300a00U});  // vadd.f32 s0, s0, s0
    f.cpu.step();
    check(f.cpu.regs.mode == mode::undefined, "VFP absente du bus : instruction indéfinie");

    Arm11 saved;
    saved.cpu.regs.r[0] = data;
    saved.arm({0xe1901f9fU, 0xe6134f13U, 0xe1802f93U, loop});  // ldrex r1, [r0] ; sadd16 r4, r3, r3 ; strex r2, r3, [r0] ; b .
    saved.cpu.step();
    saved.cpu.step();
    ravenemu::detail::BinaryWriter bytes;
    ravenemu::state::Writer writer{bytes};
    saved.cpu.serialize(writer);
    const auto state = std::move(bytes).take();
    Arm11 restored;
    ravenemu::detail::BinaryReader input{state};
    ravenemu::state::Reader reader{input};
    restored.cpu.serialize(reader);
    check(restored.cpu.regs.ge == saved.cpu.regs.ge && saved.cpu.regs.ge != 0, "GE rétabli");
    restored.load_arm(arm_code, {0xe1901f9fU, 0xe6134f13U, 0xe1802f93U, loop});
    restored.cpu.step();
    check(restored.r(2) == 0, "réservation rétablie : STREX écrit");
}

} // namespace

int main() {
    parallel_test();
    extend_test();
    saturate_test();
    multiply_test();
    exclusive_test();
    unaligned_test();
    system_test();
    state_test();
    return 0;
}
