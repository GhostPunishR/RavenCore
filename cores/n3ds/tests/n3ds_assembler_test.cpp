#include "cpu/recompiler/arm64_assembler.hpp"

#include "check.hpp"

#include <array>
#include <string>

// Chaque instruction ARM64 écrite par le recompilateur, face au mot que donne
// l'assembleur GNU pour le même texte. Ce test tourne sur tous les hôtes, y compris
// ceux qui n'exécutent pas ce code.
namespace {

using namespace ravenemu::n3ds::recompiler;
using ravenemu::testing::check;

struct Encoding {
    const char* text;
    std::uint32_t word;
    void (*write)(Assembler& code);
};

void instructions() {
    static constexpr auto encodings = std::to_array<Encoding>({
        {"br x16", 0xd61f'0200U, [](Assembler& code) { code.jump_to(16); }},
        {"ret", 0xd65f'03c0U, [](Assembler& code) { code.leave(); }},
        {"mov w3, #0x1234", 0x5282'4683U, [](Assembler& code) { code.set(3, 0x1234); }},
        {"mov w3, #-16", 0x1280'01e3U, [](Assembler& code) { code.set(3, 0xffff'fff0U); }},
        {"orr w3, wzr, #0x00ff00ff", 0x3200'9fe3U, [](Assembler& code) { code.set(3, 0x00ff'00ffU); }},
        {"mov w1, w2", 0x2a02'03e1U, [](Assembler& code) { code.move(1, 2); }},
        {"mov x19, x0", 0xaa00'03f3U, [](Assembler& code) { code.move_wide(19, 0); }},
        {"adds w1, w2, w3, asr #7", 0x2b83'1c41U, [](Assembler& code) { code.add(1, 2, 3, Shift::asr, 7, true); }},
        {"sub w1, w2, w3, lsl #31", 0x4b03'7c41U, [](Assembler& code) { code.subtract(1, 2, 3, Shift::lsl, 31); }},
        {"add x16, x23, x16, lsl #4", 0x8b10'12f0U, [](Assembler& code) { code.add_wide(16, 23, 16, Shift::lsl, 4); }},
        {"sub x1, x2, x3", 0xcb03'0041U, [](Assembler& code) { code.subtract_wide(1, 2, 3); }},
        {"add w1, w2, #0xabc", 0x112a'f041U, [](Assembler& code) { code.add_value(1, 2, 0xabc); }},
        {"adds w1, w2, #0xabc, lsl #12", 0x316a'f041U, [](Assembler& code) { code.add_value(1, 2, 0xabc, true, true); }},
        {"sub w22, w22, #48", 0x5100'c2d6U, [](Assembler& code) { code.subtract_value(22, 22, 48); }},
        {"sub sp, sp, #80", 0xd101'43ffU, [](Assembler& code) { code.move_stack(-80); }},
        {"add sp, sp, #80", 0x9101'43ffU, [](Assembler& code) { code.move_stack(80); }},
        {"adcs w1, w2, w3", 0x3a03'0041U, [](Assembler& code) { code.add_with_carry(1, 2, 3, true); }},
        {"sbc w1, w2, w3", 0x5a03'0041U, [](Assembler& code) { code.subtract_with_carry(1, 2, 3, false); }},
        {"eor w1, w2, w3, ror #9", 0x4ac3'2441U, [](Assembler& code) { code.logic(Logic::exclusive_or, 1, 2, 3, Shift::ror, 9); }},
        {"bics wzr, w2, w3, lsr #1", 0x6a63'045fU, [](Assembler& code) { code.logic(Logic::bit_and_flags, zero, 2, 3, Shift::lsr, 1, true); }},
        {"and w16, w5, #0xc0000003", 0x1202'0cb0U, [](Assembler& code) { code.logic_value(Logic::bit_and, 16, 5, *logical_immediate(0xc0000003U)); }},
        {"orr w1, w2, #0x80808080", 0x3201'c041U, [](Assembler& code) { code.logic_value(Logic::bit_or, 1, 2, *logical_immediate(0x80808080U)); }},
        {"eor w1, w2, #0x0ff00000", 0x520c'1c41U, [](Assembler& code) { code.logic_value(Logic::exclusive_or, 1, 2, *logical_immediate(0x0ff00000U)); }},
        {"and w1, w2, #0xaaaaaaaa", 0x1201'f041U, [](Assembler& code) { code.logic_value(Logic::bit_and, 1, 2, *logical_immediate(0xaaaaaaaaU)); }},
        {"orr x1, x1, x17, lsl #32", 0xaa11'8021U, [](Assembler& code) { code.or_wide(1, 1, 17, 32); }},
        {"ubfx w1, w2, #5, #9", 0x5305'3441U, [](Assembler& code) { code.extract(1, 2, 5, 9); }},
        {"sxth w1, w2", 0x1300'3c41U, [](Assembler& code) { code.extract_signed(1, 2, 0, 16); }},
        {"bfi w1, w2, #16, #16", 0x3310'3c41U, [](Assembler& code) { code.insert(1, 2, 16, 16); }},
        {"bfxil w1, w2, #0, #16", 0x3300'3c41U, [](Assembler& code) { code.insert(1, 2, 0, 16); }},
        {"lsl w1, w2, #3", 0x531d'7041U, [](Assembler& code) { code.shift(1, 2, Shift::lsl, 3); }},
        {"lsr w1, w2, #28", 0x531c'7c41U, [](Assembler& code) { code.shift(1, 2, Shift::lsr, 28); }},
        {"asr w1, w2, #31", 0x131f'7c41U, [](Assembler& code) { code.shift(1, 2, Shift::asr, 31); }},
        {"ror w1, w2, #13", 0x1382'3441U, [](Assembler& code) { code.shift(1, 2, Shift::ror, 13); }},
        {"ror w1, w2, w3", 0x1ac3'2c41U, [](Assembler& code) { code.shift_by(1, 2, Shift::ror, 3); }},
        {"lsr x1, x2, x3", 0x9ac3'2441U, [](Assembler& code) { code.shift_by_wide(1, 2, Shift::lsr, 3); }},
        {"lsr x1, x2, #32", 0xd360'fc41U, [](Assembler& code) { code.shift_right_wide(1, 2, 32); }},
        {"asr x1, x2, #16", 0x9350'fc41U, [](Assembler& code) { code.shift_right_signed_wide(1, 2, 16); }},
        {"lsl x1, x2, #32", 0xd360'7c41U, [](Assembler& code) { code.shift_left_wide(1, 2, 32); }},
        {"sxtw x1, w2", 0x9340'7c41U, [](Assembler& code) { code.extend_word(1, 2); }},
        {"extr w1, w2, w3, #11", 0x1383'2c41U, [](Assembler& code) { code.join(1, 2, 3, 11); }},
        {"rev w1, w2", 0x5ac0'0841U, [](Assembler& code) { code.reverse_bytes(1, 2); }},
        {"rev16 w1, w2", 0x5ac0'0441U, [](Assembler& code) { code.reverse_halves(1, 2); }},
        {"clz w1, w2", 0x5ac0'1041U, [](Assembler& code) { code.count_leading_zeros(1, 2); }},
        {"madd w1, w2, w3, w4", 0x1b03'1041U, [](Assembler& code) { code.multiply_add(1, 2, 3, 4); }},
        {"smaddl x1, w2, w3, x4", 0x9b23'1041U, [](Assembler& code) { code.multiply_add_wide(1, 2, 3, 4, true); }},
        {"umull x1, w2, w3", 0x9ba3'7c41U, [](Assembler& code) { code.multiply_add_wide(1, 2, 3, zero, false); }},
        {"smsubl x1, w2, w3, x4", 0x9b23'9041U, [](Assembler& code) { code.multiply_subtract_wide(1, 2, 3, 4); }},
        {"cset w1, vs", 0x1a9f'77e1U, [](Assembler& code) { code.set_if(1, 6); }},
        {"mrs x25, nzcv", 0xd53b'4219U, [](Assembler& code) { code.read_flags(25); }},
        {"msr nzcv, x25", 0xd51b'4219U, [](Assembler& code) { code.write_flags(25); }},
        {"ldrb w1, [x19, #77]", 0x3941'3661U, [](Assembler& code) { code.load(Width::byte, 1, 19, 77); }},
        {"ldr x26, [sp, #64]", 0xf940'23faU, [](Assembler& code) { code.load(Width::wide, 26, stack, 64); }},
        {"str w14, [x19, #56]", 0xb900'3a6eU, [](Assembler& code) { code.store(Width::word, 14, 19, 56); }},
        {"ldr x16, [x20, x16, lsl #3]", 0xf870'7a90U, [](Assembler& code) { code.load_at(Width::wide, 16, 20, 16, true); }},
        {"ldrh w1, [x16, x17]", 0x7871'6a01U, [](Assembler& code) { code.load_at(Width::half, 1, 16, 17); }},
        {"ldrsb w1, [x16, x17]", 0x38f1'6a01U, [](Assembler& code) { code.load_signed_at(Width::byte, 1, 16, 17); }},
        {"str w1, [x16, x17]", 0xb831'6a01U, [](Assembler& code) { code.store_at(Width::word, 1, 16, 17); }},
        {"ldp w1, w2, [x16, #8]", 0x2941'0a01U, [](Assembler& code) { code.load_pair(1, 2, 16, 8); }},
        {"stp w1, w2, [x16, #-8]", 0x293f'0a01U, [](Assembler& code) { code.store_pair(1, 2, 16, -8); }},
        {"ldp x17, x16, [x16]", 0xa940'4211U, [](Assembler& code) { code.load_pair_wide(17, 16, 16, 0); }},
        {"stp x19, x20, [sp, #16]", 0xa901'53f3U, [](Assembler& code) { code.store_pair_wide(19, 20, stack, 16); }},
        {"ldr s16, [x19, #132]", 0xbd40'8670U, [](Assembler& code) { code.load_float(16, 19, 132); }},
        {"str d0, [x19, #136]", 0xfd00'4660U, [](Assembler& code) { code.store_float(0, 19, 136, true); }},
        {"ldp s16, s17, [x16, #8]", 0x2d41'4610U, [](Assembler& code) { code.load_float_pair(16, 17, 16, 8); }},
        {"stp s16, s17, [x16]", 0x2d00'4610U, [](Assembler& code) { code.store_float_pair(16, 17, 16, 0); }},
        {"fmul s1, s2, s3", 0x1e23'0841U, [](Assembler& code) { code.compute(FloatOp::multiply, 1, 2, 3, false); }},
        {"fnmul d1, d2, d3", 0x1e63'8841U, [](Assembler& code) { code.compute(FloatOp::negated_multiply, 1, 2, 3, true); }},
        {"fadd s1, s2, s3", 0x1e23'2841U, [](Assembler& code) { code.compute(FloatOp::add, 1, 2, 3, false); }},
        {"fsub d1, d2, d3", 0x1e63'3841U, [](Assembler& code) { code.compute(FloatOp::subtract, 1, 2, 3, true); }},
        {"fdiv s1, s2, s3", 0x1e23'1841U, [](Assembler& code) { code.compute(FloatOp::divide, 1, 2, 3, false); }},
        {"fmov s1, s2", 0x1e20'4041U, [](Assembler& code) { code.compute(FloatMove::copy, 1, 2, false); }},
        {"fabs d1, d2", 0x1e60'c041U, [](Assembler& code) { code.compute(FloatMove::absolute, 1, 2, true); }},
        {"fneg s1, s2", 0x1e21'4041U, [](Assembler& code) { code.compute(FloatMove::negate, 1, 2, false); }},
        {"fsqrt d1, d2", 0x1e61'c041U, [](Assembler& code) { code.compute(FloatMove::square_root, 1, 2, true); }},
        {"fcvt d1, s2", 0x1e22'c041U, [](Assembler& code) { code.widen(1, 2); }},
        {"fcvt s1, d2", 0x1e62'4041U, [](Assembler& code) { code.narrow(1, 2); }},
        {"fcmp s1, s2", 0x1e22'2020U, [](Assembler& code) { code.compare(1, 2, false, false); }},
        {"fcmpe d1, d2", 0x1e62'2030U, [](Assembler& code) { code.compare(1, 2, true, true); }},
        {"fcmpe s1, #0.0", 0x1e20'2038U, [](Assembler& code) { code.compare_zero(1, true, false); }},
        {"fmov w1, s2", 0x1e26'0041U, [](Assembler& code) { code.float_to_register(1, 2); }},
        {"fmov s1, w2", 0x1e27'0041U, [](Assembler& code) { code.register_to_float(1, 2); }},
        {"scvtf s1, w2", 0x1e22'0041U, [](Assembler& code) { code.from_integer(1, 2, true, false); }},
        {"ucvtf d1, w2", 0x1e63'0041U, [](Assembler& code) { code.from_integer(1, 2, false, true); }},
        {"fcvtzs w1, d2", 0x1e78'0041U, [](Assembler& code) { code.to_integer(1, 2, true, true); }},
        {"fcvtzu w1, s2", 0x1e39'0041U, [](Assembler& code) { code.to_integer(1, 2, false, false); }},
        {"mrs x1, fpcr", 0xd53b'4401U, [](Assembler& code) { code.read_float_control(1); }},
        {"msr fpcr, x1", 0xd51b'4401U, [](Assembler& code) { code.write_float_control(1); }},
        {"mrs x1, fpsr", 0xd53b'4421U, [](Assembler& code) { code.read_float_status(1); }},
        {"msr fpsr, xzr", 0xd51b'443fU, [](Assembler& code) { code.write_float_status(zero); }},
    });
    for (const auto& [text, word, write] : encodings) {
        Assembler code;
        write(code);
        check(code.code().size() == 1 && code.code()[0] == word, text);
    }
}

// Une constante quelconque demande deux instructions ; un registre dans lui-même, aucune.
void sizes() {
    Assembler code;
    code.set(1, 0x1234'5678U);
    check(code.code() == std::vector<std::uint32_t>{0x52a2'4681U, 0x728a'cf01U}, "mov w1, #0x12340000 ; movk w1, #0x5678");
    code.clear();
    code.move(4, 4);
    check(code.code().empty(), "mov w4, w4 est inutile");
}

// Les constantes logiques, recalculées à partir de leurs champs.
void logical_constants() {
    const auto value_of = [](std::uint32_t fields) {
        const auto rotation = (fields >> 16U) & 0x3fU;
        const auto last = (fields >> 10U) & 0x3fU;
        std::uint32_t size = 32;
        for (auto bits = last; (bits & 0x20U) != 0; bits <<= 1U) size /= 2;
        const auto ones = (last & (size - 1U)) + 1U;
        std::uint32_t value = 0;
        for (std::uint32_t bit = 0; bit < 32; ++bit)
            if ((bit % size + rotation) % size < ones) value |= 1U << bit;
        return value;
    };
    std::uint32_t found = 0;
    for (std::uint32_t size = 2; size <= 32; size *= 2)
        for (std::uint32_t ones = 1; ones < size; ++ones)
            for (std::uint32_t rotation = 0; rotation < size; ++rotation) {
                std::uint32_t value = 0;
                for (std::uint32_t bit = 0; bit < 32; ++bit)
                    if ((bit % size + rotation) % size < ones) value |= 1U << bit;
                const auto fields = logical_immediate(value);
                check(fields.has_value() && value_of(*fields) == value, "constante logique " + std::to_string(value));
                ++found;
            }
    check(found == 1302, "toutes les constantes logiques de 32 bits");
    for (const auto value : {0U, ~0U, 5U, 0x1234'5678U, 0xff00'ff01U}) check(!logical_immediate(value), "constante sans forme logique");
}

void jumps() {
    Assembler code;
    const auto always = code.jump();
    const auto equal = code.jump_if(0);
    const auto is_zero = code.jump_if_zero(5);
    const auto not_zero = code.jump_if_not_zero(5);
    const auto wide_zero = code.jump_if_zero_wide(5);
    const auto bit = code.jump_if_bit_set(5, 28);
    for (const auto place : {always, equal, is_zero, not_zero, wide_zero, bit}) code.aim_here(place);
    const auto back = code.jump();
    const auto bit_back = code.jump_if_bit_set(5, 28);
    for (const auto place : {back, bit_back}) code.aim(place, 0);
    const std::vector<std::uint32_t> expected{0x1400'0006U, 0x5400'00a0U, 0x3400'0085U, 0x3500'0065U, 0xb400'0045U, 0x37e0'0025U, 0x17ff'fffaU, 0x37e7'ff25U};
    check(code.code() == expected, "sauts en avant et en arrière");
}

} // namespace

int main() {
    instructions();
    sizes();
    logical_constants();
    jumps();
    return 0;
}
