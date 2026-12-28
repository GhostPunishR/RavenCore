#include "cpu/recompiler/block_compiler.hpp"
#include "cpu/recompiler/host_registers.hpp"

// Produits, extensions, saturations et permutations d'octets.
namespace ravenemu::n3ds::recompiler {

using arm::ArmOp;

namespace {

constexpr unsigned register_at(std::uint32_t opcode, unsigned bit) noexcept { return (opcode >> bit) & 15U; }
constexpr bool bit_at(std::uint32_t opcode, unsigned bit) noexcept { return ((opcode >> bit) & 1U) != 0; }

} // namespace

BlockCompiler::Done BlockCompiler::translate_media(const Instruction& instruction, ArmOp operation) {
    const auto opcode = instruction.opcode;
    switch (operation) {
    case ArmOp::multiply: return multiply(instruction);
    case ArmOp::multiply_long:
    case ArmOp::multiply_double_accumulate: return multiply_long(instruction);
    case ArmOp::signed_multiply: return signed_multiply(instruction);
    case ArmOp::high_multiply: return high_multiply(instruction);
    case ArmOp::dual_multiply: return dual_multiply(instruction);
    case ArmOp::extend: return extend(instruction);
    case ArmOp::pack: return pack(instruction);
    case ArmOp::reverse: return reverse(instruction);
    case ArmOp::saturate: return saturate(instruction);
    case ArmOp::count_leading_zeros:
        if (register_at(opcode, 12) == 15 || register_at(opcode, 0) == 15) return Done::unsupported;
        code_.count_leading_zeros(register_at(opcode, 12), register_at(opcode, 0));
        return Done::next;
    default: return Done::unsupported;
    }
}

BlockCompiler::Done BlockCompiler::multiply(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rd = register_at(opcode, 16);
    const auto rn = register_at(opcode, 12);
    const auto rs = register_at(opcode, 8);
    const auto rm = register_at(opcode, 0);
    const auto accumulates = bit_at(opcode, 21);
    if (rd == 15 || rs == 15 || rm == 15 || (accumulates && rn == 15)) return Done::unsupported;
    const auto with_flags = bit_at(opcode, 20) && live(flag::negative | flag::zero);
    const auto kept = current_->live & (flag::carry | flag::overflow);
    if (with_flags && kept != 0) code_.read_flags(host::flags);
    code_.multiply_add(rd, rm, rs, accumulates ? rn : zero);
    if (with_flags && kept != 0) merge_flags(rd, kept, false);
    else if (with_flags) code_.logic(Logic::bit_and_flags, zero, rd, rd);
    return Done::next;
}

// UMULL, UMLAL, SMULL, SMLAL et UMAAL. Avec S, N et Z viennent des 64 bits : rare,
// l'interpréteur s'en charge.
BlockCompiler::Done BlockCompiler::multiply_long(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto high = register_at(opcode, 16);
    const auto low = register_at(opcode, 12);
    const auto rs = register_at(opcode, 8);
    const auto rm = register_at(opcode, 0);
    if (high == 15 || low == 15 || rs == 15 || rm == 15) return Done::unsupported;
    if (operation_of(opcode) == ArmOp::multiply_double_accumulate) {
        code_.multiply_add_wide(host::scratch, rm, rs, low, false);
        code_.add_wide(host::scratch, host::scratch, high);
    } else {
        if (bit_at(opcode, 20)) return Done::unsupported;
        const auto accumulates = bit_at(opcode, 21);
        if (accumulates) code_.or_wide(host::scratch, low, high, 32);
        code_.multiply_add_wide(host::scratch, rm, rs, accumulates ? host::scratch : zero, bit_at(opcode, 22));
    }
    code_.move(low, host::scratch);
    code_.shift_right_wide(high, host::scratch, 32);
    return Done::next;
}

// Moitié haute ou basse d'un registre, étendue avec son signe sur 32 bits.
void BlockCompiler::half(Host destination, Host value, bool top) { code_.extract_signed(destination, value, top ? 16 : 0, 16); }

// Q se lève si les 64 bits de `wide` ne tiennent pas dans 32 bits signés.
void BlockCompiler::mark_if_overflowed(Host wide) {
    code_.extend_word(host::value, wide);
    code_.subtract_wide(host::value, host::value, wide);
    const auto fits = code_.jump_if_zero_wide(host::value);
    code_.set(host::value, 1);
    code_.store(Width::byte, host::value, host::state, layout_.sticky_overflow);
    code_.aim_here(fits);
}

// SMULxy, SMLAxy, SMULWy, SMLAWy et SMLALxy.
BlockCompiler::Done BlockCompiler::signed_multiply(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rd = register_at(opcode, 16);
    const auto rn = register_at(opcode, 12);
    const auto rs = register_at(opcode, 8);
    const auto rm = register_at(opcode, 0);
    const auto kind = (opcode >> 21U) & 3U;
    const auto x = bit_at(opcode, 5);
    const auto accumulates = kind == 0 || kind == 2 || (kind == 1 && !x);
    if (rd == 15 || rs == 15 || rm == 15 || (accumulates && rn == 15)) return Done::unsupported;
    constexpr auto product = host::scratch;
    half(host::scratch2, rs, bit_at(opcode, 6));
    if (kind == 1) {
        code_.multiply_add_wide(product, rm, host::scratch2, zero, true);
        code_.shift_right_signed_wide(product, product, 16);
    } else {
        half(product, rm, x);
        code_.multiply_add_wide(product, product, host::scratch2, zero, true);
    }
    if (kind == 2) {
        code_.or_wide(host::scratch2, rn, rd, 32);
        code_.add_wide(product, product, host::scratch2);
        code_.move(rn, product);
        code_.shift_right_wide(rd, product, 32);
        return Done::next;
    }
    if (accumulates) {
        code_.extend_word(host::scratch2, rn);
        code_.add_wide(product, product, host::scratch2);
        mark_if_overflowed(product);
    }
    code_.move(rd, product);
    return Done::next;
}

// SMMUL, SMMLA et SMMLS.
BlockCompiler::Done BlockCompiler::high_multiply(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rd = register_at(opcode, 16);
    const auto ra = register_at(opcode, 12);
    const auto rs = register_at(opcode, 8);
    const auto rm = register_at(opcode, 0);
    if (rd == 15 || rs == 15 || rm == 15) return Done::unsupported;
    auto start = zero;
    if (ra != 15) {
        code_.shift_left_wide(host::scratch, ra, 32);
        start = host::scratch;
    }
    if (bit_at(opcode, 6)) code_.multiply_subtract_wide(host::scratch, rm, rs, start);
    else code_.multiply_add_wide(host::scratch, rm, rs, start, true);
    if (bit_at(opcode, 5)) {
        code_.set(host::scratch2, 0x8000'0000U);
        code_.add_wide(host::scratch, host::scratch, host::scratch2);
    }
    code_.shift_right_wide(rd, host::scratch, 32);
    return Done::next;
}

// SMUAD, SMUSD, SMLAD, SMLSD, SMLALD et SMLSLD.
BlockCompiler::Done BlockCompiler::dual_multiply(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rd = register_at(opcode, 16);
    const auto ra = register_at(opcode, 12);
    const auto rs = register_at(opcode, 8);
    const auto rm = register_at(opcode, 0);
    const auto crossed = bit_at(opcode, 5);
    const auto wide = bit_at(opcode, 22);
    if (rd == 15 || rs == 15 || rm == 15 || (wide && ra == 15)) return Done::unsupported;
    constexpr auto sum = host::scratch;
    half(host::scratch, rm, false);
    half(host::scratch2, rs, crossed);
    code_.multiply_add_wide(sum, host::scratch, host::scratch2, zero, true);
    half(host::scratch2, rm, true);
    half(host::value, rs, !crossed);
    if (bit_at(opcode, 6)) code_.multiply_subtract_wide(sum, host::scratch2, host::value, sum);
    else code_.multiply_add_wide(sum, host::scratch2, host::value, sum, true);
    if (wide) {
        code_.or_wide(host::scratch2, ra, rd, 32);
        code_.add_wide(sum, sum, host::scratch2);
        code_.move(ra, sum);
        code_.shift_right_wide(rd, sum, 32);
        return Done::next;
    }
    if (ra != 15) {
        code_.extend_word(host::scratch2, ra);
        code_.add_wide(sum, sum, host::scratch2);
    }
    mark_if_overflowed(sum);
    code_.move(rd, sum);
    return Done::next;
}

// SXTB, SXTH, UXTB, UXTH et UXTB16, avec ou sans addition.
BlockCompiler::Done BlockCompiler::extend(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rn = register_at(opcode, 16);
    const auto rd = register_at(opcode, 12);
    const auto rm = register_at(opcode, 0);
    const auto width = (opcode >> 20U) & 3U;
    const auto is_unsigned = bit_at(opcode, 22);
    const auto rotation = ((opcode >> 10U) & 3U) * 8U;
    if (rd == 15 || rm == 15 || (width == 0 && (!is_unsigned || rn != 15))) return Done::unsupported;
    const auto bits = width == 3 ? 16U : 8U;
    auto from = rm;
    auto first = rotation;
    if (rotation != 0 && (width == 0 || rotation + bits > 32)) {
        code_.shift(host::scratch, rm, Shift::ror, rotation);
        from = host::scratch;
        first = 0;
    }
    const auto result = rn == 15 ? rd : host::scratch;
    if (width == 0) code_.logic_value(Logic::bit_and, result, from, *logical_immediate(0x00ff'00ffU));
    else if (is_unsigned) code_.extract(result, from, first, bits);
    else code_.extract_signed(result, from, first, bits);
    if (rn != 15) code_.add(rd, rn, result);
    return Done::next;
}

BlockCompiler::Done BlockCompiler::pack(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rn = register_at(opcode, 16);
    const auto rd = register_at(opcode, 12);
    const auto rm = register_at(opcode, 0);
    const auto amount = (opcode >> 7U) & 31U;
    if (rn == 15 || rd == 15 || rm == 15) return Done::unsupported;
    if (bit_at(opcode, 6)) {  // PKHTB : moitié haute de Rn, moitié basse de Rm décalé
        code_.shift(host::scratch2, rm, Shift::asr, amount == 0 ? 31 : amount);
        code_.move(host::scratch, rn);
        code_.insert(host::scratch, host::scratch2, 0, 16);
    } else {  // PKHBT : moitié basse de Rn, moitié haute de Rm décalé
        if (amount == 0) code_.move(host::scratch, rm);
        else code_.shift(host::scratch, rm, Shift::lsl, amount);
        code_.insert(host::scratch, rn, 0, 16);
    }
    code_.move(rd, host::scratch);
    return Done::next;
}

BlockCompiler::Done BlockCompiler::reverse(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rd = register_at(opcode, 12);
    const auto rm = register_at(opcode, 0);
    if (rd == 15 || rm == 15) return Done::unsupported;
    if (!bit_at(opcode, 7)) {
        code_.reverse_bytes(rd, rm);
        return Done::next;
    }
    code_.reverse_halves(rd, rm);
    if (bit_at(opcode, 22)) code_.extract_signed(rd, rd, 0, 16);
    return Done::next;
}

// SSAT et USAT ; les formes à deux moitiés restent à l'interpréteur. La valeur
// tient dans ses bits si les étendre la redonne ; sinon la borne vient du signe.
BlockCompiler::Done BlockCompiler::saturate(const Instruction& instruction) {
    const auto opcode = instruction.opcode;
    const auto rd = register_at(opcode, 12);
    const auto rm = register_at(opcode, 0);
    if (((opcode >> 4U) & 3U) == 3 || rd == 15 || rm == 15) return Done::unsupported;
    const auto is_signed = !bit_at(opcode, 22);
    const auto bits = ((opcode >> 16U) & 31U) + (is_signed ? 1U : 0U);
    if (bits == 0) return Done::unsupported;
    const auto amount = (opcode >> 7U) & 31U;
    constexpr auto shifted = host::scratch;
    if (bit_at(opcode, 6)) code_.shift(shifted, rm, Shift::asr, amount == 0 ? 31 : amount);
    else if (amount != 0) code_.shift(shifted, rm, Shift::lsl, amount);
    else code_.move(shifted, rm);
    if (is_signed) code_.extract_signed(host::scratch2, shifted, 0, bits);
    else code_.extract(host::scratch2, shifted, 0, bits);
    code_.subtract(host::value, host::scratch2, shifted);
    const auto fits = code_.jump_if_zero(host::value);
    // Signe étendu : 0 ou -1, à combiner avec la plus grande valeur.
    code_.shift(host::scratch2, shifted, Shift::asr, 31);
    code_.set(host::value, (1U << (bits - (is_signed ? 1U : 0U))) - 1U);
    code_.logic(is_signed ? Logic::exclusive_or : Logic::bit_and, host::scratch2, host::value, host::scratch2, Shift::lsl, 0, !is_signed);
    code_.set(host::value, 1);
    code_.store(Width::byte, host::value, host::state, layout_.sticky_overflow);
    code_.aim_here(fits);
    code_.move(rd, host::scratch2);
    return Done::next;
}

} // namespace ravenemu::n3ds::recompiler
