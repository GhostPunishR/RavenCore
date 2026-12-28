#pragma once

// Instructions « médias » de l'ARMv6 : calculs sur les octets et les moitiés
// d'un registre, extensions, saturations, permutations d'octets et produits
// doubles. Écrit d'après le manuel de référence de l'architecture ARM (DDI
// 0100I). Inclus par cpu.hpp.
namespace ravenemu::arm {

namespace detail {

struct ParallelLane {
    std::uint32_t value;
    bool greater_equal;
};

// Une case de `Width` bits : somme ou différence exacte, puis, selon `Mode`
// (bits 22-20 de l'instruction), reste, saturation ou moitié. GE dit si un résultat signé est positif ou nul ; en non signé, si
// l'addition a une retenue ou si la soustraction n'emprunte pas.
template <std::uint32_t Mode, unsigned Width>
constexpr ParallelLane parallel_lane(std::uint32_t left, std::uint32_t right, bool subtract) noexcept {
    constexpr auto mask = (1U << Width) - 1U;
    constexpr auto is_signed = Mode < 4;
    const auto widen = [](std::uint32_t value) {
        value &= mask;
        return static_cast<std::int32_t>(is_signed ? sign_extend(value, Width) : value);
    };
    const auto exact = subtract ? widen(left) - widen(right) : widen(left) + widen(right);
    constexpr auto behaviour = Mode & 3U;
    if constexpr (behaviour == 2) {
        constexpr auto low = is_signed ? -(1 << (Width - 1U)) : 0;
        constexpr auto high = static_cast<std::int32_t>(is_signed ? mask >> 1U : mask);
        return {static_cast<std::uint32_t>(exact < low ? low : exact > high ? high : exact) & mask, false};
    } else if constexpr (behaviour == 3) {
        return {static_cast<std::uint32_t>(exact >> 1) & mask, false};
    } else {
        const auto carries = !is_signed && !subtract;
        return {static_cast<std::uint32_t>(exact) & mask, exact >= (carries ? 1 << Width : 0)};
    }
}

constexpr std::uint32_t reverse_bytes(std::uint32_t value) noexcept {
    return (value >> 24U) | ((value >> 8U) & 0xff00U) | ((value << 8U) & 0x00ff'0000U) | (value << 24U);
}
// Octets échangés dans chaque moitié.
constexpr std::uint32_t reverse_halves(std::uint32_t value) noexcept {
    return ((value >> 8U) & 0x00ff'00ffU) | ((value << 8U) & 0xff00'ff00U);
}

// Borne `value` à `bits` bits, signés ou non.
constexpr std::uint32_t saturate_to(std::int64_t value, unsigned bits, bool is_signed, bool& saturated) noexcept {
    const auto high = (std::int64_t{1} << (is_signed ? bits - 1U : bits)) - 1;
    const auto low = is_signed ? -high - 1 : std::int64_t{0};
    if (value < low || value > high) {
        saturated = true;
        value = value < low ? low : high;
    }
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(value));
}

} // namespace detail

// SADD16, QADD8, UHSUB16… : bits 22-20 pour le genre, 7-5 pour l'opération.
// ADDSUBX et SUBADDX croisent les moitiés de Rm. Seuls les calculs sans
// saturation ni moitié règlent GE.
template <Architecture Arch, Bus BusType>
template <std::uint32_t Bits>
void Cpu<Arch, BusType>::arm_parallel(std::uint32_t opcode) {
    constexpr auto mode = (Bits >> 20U) & 7U;
    constexpr auto operation = (Bits >> 5U) & 7U;
    const auto rn = regs.r[(opcode >> 16U) & 15U];
    auto rm = regs.r[opcode & 15U];
    std::uint32_t result{};
    std::uint32_t greater_equal{};
    if constexpr (operation >= 4) {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            const auto lane = detail::parallel_lane<mode, 8>(rn >> shift, rm >> shift, operation == 7);
            result |= lane.value << shift;
            if (lane.greater_equal) greater_equal |= 1U << (shift / 8U);
        }
    } else {
        constexpr auto crossed = operation == 1 || operation == 2;
        if (crossed) rm = std::rotr(rm, 16);
        const auto low = detail::parallel_lane<mode, 16>(rn, rm, operation == 1 || operation == 3);
        const auto high = detail::parallel_lane<mode, 16>(rn >> 16U, rm >> 16U, operation >= 2);
        result = low.value | (high.value << 16U);
        greater_equal = (low.greater_equal ? 3U : 0U) | (high.greater_equal ? 12U : 0U);
    }
    if constexpr ((mode & 3U) == 1) regs.ge = static_cast<std::uint8_t>(greater_equal);
    write_register((opcode >> 12U) & 15U, result);
}

// SXTB, SXTH, UXTB, UXTH et leurs variantes à deux octets (SXTB16, UXTB16),
// avec addition de Rn sauf s'il vaut 15.
template <Architecture Arch, Bus BusType>
template <std::uint32_t Bits>
void Cpu<Arch, BusType>::arm_extend(std::uint32_t opcode) {
    constexpr auto width = (Bits >> 20U) & 3U;  // 0 : deux octets ; 2 : un octet ; 3 : une moitié
    constexpr auto is_unsigned = ((Bits >> 22U) & 1U) != 0;
    const auto rotated = std::rotr(regs.r[opcode & 15U], static_cast<int>(((opcode >> 10U) & 3U) * 8U));
    const auto rn = (opcode >> 16U) & 15U;
    const auto base = rn == 15 ? 0U : regs.r[rn];
    const auto extend = [](std::uint32_t value, unsigned bits) {
        value &= (1U << bits) - 1U;
        return is_unsigned ? value : detail::sign_extend(value, bits);
    };
    std::uint32_t result{};
    if constexpr (width == 0)
        result = ((base + extend(rotated, 8)) & 0xffffU) | (((base >> 16U) + extend(rotated >> 16U, 8)) << 16U);
    else result = base + extend(rotated, width == 2 ? 8 : 16);
    write_register((opcode >> 12U) & 15U, result);
}

// PKHBT, PKHTB : une moitié de Rn, l'autre de Rm décalé.
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_pack(std::uint32_t opcode) {
    const auto rn = regs.r[(opcode >> 16U) & 15U];
    const auto rm = regs.r[opcode & 15U];
    const auto amount = (opcode >> 7U) & 31U;
    const auto top_from_rn = ((opcode >> 6U) & 1U) != 0;
    const auto result = top_from_rn ? (rn & 0xffff'0000U) | (shift_by_immediate<2>(rm, amount).value & 0xffffU)
                                    : (rn & 0xffffU) | ((rm << amount) & 0xffff'0000U);
    write_register((opcode >> 12U) & 15U, result);
}

// SEL : chaque octet vient de Rn ou de Rm, selon GE.
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_select(std::uint32_t opcode) {
    std::uint32_t mask{};
    for (unsigned byte = 0; byte < 4; ++byte)
        if (((static_cast<std::uint32_t>(regs.ge) >> byte) & 1U) != 0) mask |= 0xffU << (8U * byte);
    write_register((opcode >> 12U) & 15U, (regs.r[(opcode >> 16U) & 15U] & mask) | (regs.r[opcode & 15U] & ~mask));
}

// SSAT, USAT : Rm décalé, borné. SSAT16, USAT16 : ses deux moitiés. Q marque
// une saturation.
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_saturate(std::uint32_t opcode) {
    const auto is_signed = ((opcode >> 22U) & 1U) == 0;
    const auto halves = ((opcode >> 4U) & 3U) == 3;
    const auto rm = regs.r[opcode & 15U];
    const auto bits = ((opcode >> 16U) & (halves ? 15U : 31U)) + (is_signed ? 1U : 0U);
    bool saturated = false;
    std::uint32_t result{};
    if (halves) {
        const auto low = detail::saturate_to(detail::signed_half(rm, false), bits, is_signed, saturated);
        const auto high = detail::saturate_to(detail::signed_half(rm, true), bits, is_signed, saturated);
        result = (low & 0xffffU) | (high << 16U);
    } else {
        const auto amount = (opcode >> 7U) & 31U;
        const auto shifted = ((opcode >> 6U) & 1U) != 0 ? shift_by_immediate<2>(rm, amount).value : rm << amount;
        result = detail::saturate_to(detail::as_signed(shifted), bits, is_signed, saturated);
    }
    if (saturated) regs.q = true;
    write_register((opcode >> 12U) & 15U, result);
}

// REV, REV16, REVSH.
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_reverse(std::uint32_t opcode) {
    const auto rm = regs.r[opcode & 15U];
    const auto halves = detail::reverse_halves(rm);
    std::uint32_t result{};
    if (((opcode >> 7U) & 1U) == 0) result = detail::reverse_bytes(rm);
    else result = ((opcode >> 22U) & 1U) != 0 ? detail::sign_extend(halves & 0xffffU, 16) : halves;
    write_register((opcode >> 12U) & 15U, result);
}

// SMLAD, SMLSD (SMUAD et SMUSD sans accumulateur), et SMLALD, SMLSLD sur 64
// bits : deux produits de moitiés, ajoutés ou soustraits ; X croise Rs. Q marque
// un débordement des formes de 32 bits.
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_dual_multiply(std::uint32_t opcode) {
    const auto rd = (opcode >> 16U) & 15U;
    const auto ra = (opcode >> 12U) & 15U;
    const auto rm = regs.r[opcode & 15U];
    auto rs = regs.r[(opcode >> 8U) & 15U];
    if (((opcode >> 5U) & 1U) != 0) rs = std::rotr(rs, 16);
    const auto first = detail::signed_half(rm, false) * detail::signed_half(rs, false);
    const auto second = detail::signed_half(rm, true) * detail::signed_half(rs, true);
    const auto both = ((opcode >> 6U) & 1U) != 0 ? first - second : first + second;
    if (((opcode >> 22U) & 1U) != 0) {
        bus_.internal(1);
        const auto sum = ((static_cast<std::uint64_t>(regs.r[rd]) << 32U) | regs.r[ra]) + static_cast<std::uint64_t>(both);
        write_register(ra, static_cast<std::uint32_t>(sum));
        write_register(rd, static_cast<std::uint32_t>(sum >> 32U));
        return;
    }
    const auto sum = both + (ra == 15 ? 0 : detail::as_signed(regs.r[ra]));
    const auto result = static_cast<std::uint32_t>(static_cast<std::uint64_t>(sum));
    if (sum != detail::as_signed(result)) regs.q = true;
    write_register(rd, result);
}

// SMMLA, SMMLS, SMMUL : moitié haute du produit, arrondie si R (bit 5).
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_high_multiply(std::uint32_t opcode) {
    const auto ra = (opcode >> 12U) & 15U;
    const auto product = static_cast<std::uint64_t>(detail::as_signed(regs.r[opcode & 15U]) *
                                                    detail::as_signed(regs.r[(opcode >> 8U) & 15U]));
    auto sum = ra == 15 ? 0U : static_cast<std::uint64_t>(regs.r[ra]) << 32U;
    sum = ((opcode >> 6U) & 1U) != 0 ? sum - product : sum + product;
    if (((opcode >> 5U) & 1U) != 0) sum += 0x8000'0000U;
    bus_.internal(1);
    write_register((opcode >> 16U) & 15U, static_cast<std::uint32_t>(sum >> 32U));
}

// USAD8, USADA8 : somme des écarts entre les octets de Rm et de Rs.
template <Architecture Arch, Bus BusType>
void Cpu<Arch, BusType>::arm_sum_of_differences(std::uint32_t opcode) {
    const auto ra = (opcode >> 12U) & 15U;
    auto sum = ra == 15 ? 0U : regs.r[ra];
    for (unsigned shift = 0; shift < 32; shift += 8) {
        const auto left = (regs.r[opcode & 15U] >> shift) & 0xffU;
        const auto right = (regs.r[(opcode >> 8U) & 15U] >> shift) & 0xffU;
        sum += left > right ? left - right : right - left;
    }
    write_register((opcode >> 16U) & 15U, sum);
}

// Thumb, 0xB200 : SXTH, SXTB, UXTH, UXTB. 0xBA00 : REV, REV16, REVSH.
template <Architecture Arch, Bus BusType>
template <std::uint32_t Bits>
void Cpu<Arch, BusType>::thumb_media(std::uint32_t opcode) {
    const auto rm = regs.r[(opcode >> 3U) & 7U];
    const auto operation = (opcode >> 6U) & 3U;
    std::uint32_t result{};
    if constexpr ((Bits & 0x0f00U) == 0x0200U) {
        const auto bits = (operation & 1U) != 0 ? 8U : 16U;
        const auto low = rm & ((1U << bits) - 1U);
        result = (operation & 2U) != 0 ? low : detail::sign_extend(low, bits);
    } else {
        if (operation == 2) {
            undefined_instruction();
            return;
        }
        if (operation == 0) result = detail::reverse_bytes(rm);
        else result = operation == 1 ? detail::reverse_halves(rm) : detail::sign_extend(detail::reverse_halves(rm) & 0xffffU, 16);
    }
    regs.r[opcode & 7U] = result;
}

} // namespace ravenemu::arm
