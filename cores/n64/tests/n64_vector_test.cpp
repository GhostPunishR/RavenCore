#include "check.hpp"
#include "signal_program.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <string>

// Unité vectorielle du RSP : calculs, drapeaux, inverses.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

struct Random {
    std::uint32_t state = 0x2545F491;
    std::uint32_t next() {
        state ^= state << 13U;
        state ^= state >> 17U;
        state ^= state << 5U;
        return state;
    }
    // Souvent une valeur proche des bornes, où les règles changent.
    std::uint16_t lane() {
        constexpr std::array<std::uint16_t, 8> edges{0, 1, 0x7FFF, 0x8000, 0x8001, 0xFFFF, 0xFFFE, 0x4000};
        const auto value = next();
        return (value & 0x30000U) == 0 ? edges[value & 7U] : static_cast<std::uint16_t>(value);
    }
    Lanes lanes() {
        Lanes result;
        for (auto& lane_value : result) lane_value = lane();
        return result;
    }
};

std::int64_t as_signed(std::uint16_t value) { return static_cast<std::int16_t>(value); }
std::uint16_t clamp16(std::int64_t value) { return static_cast<std::uint16_t>(std::clamp<std::int64_t>(value, -32768, 32767)); }
Lanes lanes_of(std::uint16_t value) {
    Lanes lanes;
    lanes.fill(value);
    return lanes;
}

// L'accumulateur d'une voie, relu par trois VSAR, son signe étendu.
std::array<std::int64_t, lane_count> accumulator(VectorUnit& unit) {
    for (unsigned part = 0; part < 3; ++part) unit.execute(mips::vector(0x1D, 29 + part, 0, 0, 8 + part));
    std::array<std::int64_t, lane_count> result{};
    for (unsigned i = 0; i < lane_count; ++i) {
        result[i] = as_signed(unit.vector(29).lanes[i]) * 0x100000000LL + unit.vector(30).lanes[i] * 0x10000LL + unit.vector(31).lanes[i];
    }
    return result;
}

// Les mêmes opérations, écrites sur un accumulateur de 48 bits d'un seul tenant.
struct Model {
    std::int64_t total = 0;

    static std::int64_t wrap(std::int64_t value) {
        const auto bits = static_cast<std::uint64_t>(value) & 0xFFFFFFFFFFFFULL;
        return static_cast<std::int64_t>(bits ^ 0x800000000000ULL) - 0x800000000000LL;
    }
    static std::int64_t floor_shift(std::int64_t value) { return value >> 16; }
    std::uint16_t middle() const { return clamp16(floor_shift(total)); }
    std::uint16_t low() const {
        const auto high = floor_shift(total);
        return high < -32768 ? 0 : high > 32767 ? 0xFFFF : static_cast<std::uint16_t>(total & 0xFFFF);
    }
    std::uint16_t positive() const {
        const auto high = floor_shift(total);
        return high < 0 ? 0 : high > 32767 ? 0xFFFF : static_cast<std::uint16_t>(high);
    }

    std::uint16_t run(unsigned function, std::uint16_t s, std::uint16_t t) {
        const std::int64_t us = s, ut = t, ss = as_signed(s), st = as_signed(t);
        if (function < 8 && function != 2) total = 0;
        switch (function) {
        case 0x00: total = 2 * ss * st + 0x8000; return middle();
        case 0x01: total = 2 * ss * st + 0x8000; return positive();
        case 0x04: total = (us * ut) >> 16; return low();
        case 0x05: total = ss * ut; return middle();
        case 0x06: total = us * st; return static_cast<std::uint16_t>(total & 0xFFFF);
        case 0x07: total = ss * st * 0x10000; return middle();
        case 0x08: total = wrap(total + 2 * ss * st); return middle();
        case 0x09: total = wrap(total + 2 * ss * st); return positive();
        case 0x0C: total = wrap(total + ((us * ut) >> 16)); return low();
        case 0x0D: total = wrap(total + ss * ut); return middle();
        case 0x0E: total = wrap(total + us * st); return low();
        default: total = wrap(total + ss * st * 0x10000); return middle();
        }
    }
};

void products_follow_a_wide_accumulator() {
    constexpr std::array<unsigned, 12> functions{0, 1, 4, 5, 6, 7, 8, 9, 0xC, 0xD, 0xE, 0xF};
    Random random;
    VectorUnit unit;
    std::array<Model, lane_count> models;
    for (int round = 0; round < 200'000; ++round) {
        // Surtout des cumuls : l'accumulateur grandit jusqu'à déborder.
        const auto choice = random.next();
        const unsigned function = (choice & 0x700U) != 0 ? functions[6 + choice % 6] : functions[choice % 12];
        const auto s = random.lanes();
        const auto t = random.lanes();
        const unsigned element = (choice >> 16U) & 15U;
        unit.set_vector(1, s);
        unit.set_vector(2, t);
        unit.execute(mips::vector(function, 3, 1, 2, element));
        const auto totals = accumulator(unit);
        for (unsigned i = 0; i < lane_count; ++i) {
            const auto expected = models[i].run(function, s[i], t[selected_lane(element, i)]);
            check(unit.vector(3).lanes[i] == expected && totals[i] == models[i].total, "produit de fonction " + std::to_string(function));
        }
    }
}

void element_field_repeats_lanes() {
    VectorUnit unit;
    const Lanes t{0, 1, 2, 3, 4, 5, 6, 7};
    const auto picked = [&](unsigned element) {
        unit.set_vector(2, t);
        unit.execute(mips::vector(0x2A, 2, 0, 2, element)); // VOR avec zéro, sur place
        return unit.vector(2).lanes;
    };
    check(picked(0) == t && picked(1) == t, "tout le vecteur");
    check(picked(2) == Lanes{0, 0, 2, 2, 4, 4, 6, 6} && picked(3) == Lanes{1, 1, 3, 3, 5, 5, 7, 7}, "quarts");
    check(picked(4) == Lanes{0, 0, 0, 0, 4, 4, 4, 4} && picked(7) == Lanes{3, 3, 3, 3, 7, 7, 7, 7}, "moitiés");
    check(picked(8) == lanes_of(0) && picked(13) == lanes_of(5), "une voie partout");
}

void sums_chain_through_the_carry() {
    // Une addition et une soustraction de 32 bits : VADDC puis VADD, VSUBC puis VSUB.
    Random random;
    VectorUnit unit;
    for (int round = 0; round < 20'000; ++round) {
        const auto high_s = random.lanes(), low_s = random.lanes(), high_t = random.lanes(), low_t = random.lanes();
        unit.set_vector(1, high_s);
        unit.set_vector(2, low_s);
        unit.set_vector(3, high_t);
        unit.set_vector(4, low_t);
        const bool minus = (round & 1) != 0;
        unit.execute(mips::vector(minus ? 0x15 : 0x14, 6, 2, 4));
        unit.execute(mips::vector(minus ? 0x11 : 0x10, 5, 1, 3));
        for (unsigned i = 0; i < lane_count; ++i) {
            const auto s = as_signed(high_s[i]) * 0x10000 + low_s[i];
            const auto t = as_signed(high_t[i]) * 0x10000 + low_t[i];
            const auto exact = minus ? s - t : s + t;
            check(unit.vector(6).lanes[i] == static_cast<std::uint16_t>(exact & 0xFFFF), "moitié basse");
            check(unit.vector(5).lanes[i] == clamp16(exact >> 16), "moitié haute, bornée, avec la retenue");
        }
        check(unit.read_flags(0) == 0, "la retenue est consommée");
    }
    unit.set_vector(1, {0xFFFF, 0, 1, 0x8000, 5, 5, 5, 5});
    unit.set_vector(2, {1, 1, 1, 0x8000, 5, 5, 5, 6});
    unit.execute(mips::vector(0x15, 3, 1, 2));
    check(unit.read_flags(0) == 0xFFFF8382U, "VSUBC note les emprunts et les voies différentes");
    unit.set_vector(1, {0xFFFF, 0, 1, 0x8000, 0x7FFF, 0xFFFF, 0, 1});
    unit.set_vector(2, {0x8000, 5, 0x8000, 0x8000, 0xFFFF, 5, 0, 0});
    unit.execute(mips::vector(0x13, 3, 1, 2)); // VABS
    check(unit.vector(3).lanes == Lanes{0x7FFF, 0, 0x8000, 0x7FFF, 0xFFFF, 0xFFFB, 0, 0}, "VABS prend le signe de l'autre, borné");
    check(static_cast<std::uint16_t>(accumulator(unit)[0]) == 0x8000, "l'accumulateur garde la valeur non bornée");
}

void logic_works_bit_by_bit() {
    VectorUnit unit;
    const auto combine = [&](unsigned function) {
        unit.set_vector(1, lanes_of(0x0FF0));
        unit.set_vector(2, lanes_of(0x3C3C));
        unit.execute(mips::vector(function, 3, 1, 2));
        const auto value = unit.vector(3).lanes[5];
        check((accumulator(unit)[5] & 0xFFFF) == value, "l'accumulateur reçoit le résultat");
        return value;
    };
    check(combine(0x28) == 0x0C30 && combine(0x29) == 0xF3CF, "VAND et VNAND");
    check(combine(0x2A) == 0x3FFC && combine(0x2B) == 0xC003, "VOR et VNOR");
    check(combine(0x2C) == 0x33CC && combine(0x2D) == 0xCC33, "VXOR et VNXOR");
}

void comparisons_choose_lanes() {
    VectorUnit unit;
    const Lanes s{1, 2, 3, 0xFFFF, 0x8000, 5, 5, 5};
    const Lanes t{2, 2, 2, 1, 0x7FFF, 5, 5, 5};
    const auto compare = [&](unsigned function, std::uint32_t carry) {
        unit.set_vector(1, s);
        unit.set_vector(2, t);
        unit.write_flags(0, carry);
        unit.write_flags(1, 0xFF00);
        unit.execute(mips::vector(function, 3, 1, 2));
        check(unit.read_flags(0) == 0, "une comparaison efface VCO");
        return unit.read_flags(1);
    };
    check(compare(0x20, 0) == 0x19 && unit.vector(3).lanes == Lanes{1, 2, 2, 0xFFFF, 0x8000, 5, 5, 5}, "VLT rend le plus petit");
    check(compare(0x23, 0) == 0xE6 && unit.vector(3).lanes == Lanes{2, 2, 3, 1, 0x7FFF, 5, 5, 5}, "VGE le plus grand");
    check(compare(0x20, 0x6040) == 0x59, "à égalité, VLT est vrai s'il reste un emprunt sur des voies différentes");
    check(compare(0x23, 0x6040) == 0xA6, "et VGE est faux");
    check(compare(0x20, 0x0040) == 0x19 && compare(0x23, 0x0040) == 0xE6, "un emprunt sur des voies égales ne compte pas");
    check(compare(0x21, 0x4000) == 0xA2 && unit.vector(3).lanes == t, "VEQ : fausse si les moitiés basses différaient");
    check(compare(0x22, 0x4000) == 0x5D && unit.vector(3).lanes == s, "VNE : vraie dans ce cas");
    unit.write_flags(1, 0x0F);
    unit.execute(mips::vector(0x27, 3, 1, 2));
    check(unit.vector(3).lanes == Lanes{1, 2, 3, 0xFFFF, 0x7FFF, 5, 5, 5} && unit.read_flags(1) == 0x0F, "VMRG suit VCC sans le changer");
}

// VCH puis VCL bornent un nombre de 32 bits entre -t et t. C'est leur usage :
// découper une scène au bord de l'écran.
void clipping_bounds_wide_numbers() {
    Random random;
    VectorUnit unit;
    for (int round = 0; round < 50'000; ++round) {
        Lanes high_s, low_s, high_t, low_t;
        for (unsigned i = 0; i < lane_count; ++i) {
            const auto bound = static_cast<std::int32_t>(random.next() >> (1U + random.next() % 31U));
            // À un ou deux près de la borne, dans une moitié ou dans l'autre.
            const auto near = static_cast<std::int32_t>(random.next() % 5U) - 2 + (static_cast<std::int32_t>(random.next() % 3U) - 1) * 0x10000;
            const auto pick = random.next() % 4U;
            const auto value = pick == 0 ? bound + near : pick == 1 ? -bound + near : static_cast<std::int32_t>(random.next()) >> (random.next() % 31U);
            high_s[i] = static_cast<std::uint16_t>(static_cast<std::uint32_t>(value) >> 16U);
            low_s[i] = static_cast<std::uint16_t>(value);
            high_t[i] = static_cast<std::uint16_t>(static_cast<std::uint32_t>(bound) >> 16U);
            low_t[i] = static_cast<std::uint16_t>(bound);
        }
        unit.set_vector(1, high_s);
        unit.set_vector(2, low_s);
        unit.set_vector(3, high_t);
        unit.set_vector(4, low_t);
        unit.execute(mips::vector(0x25, 5, 1, 3));
        unit.execute(mips::vector(0x24, 6, 2, 4));
        const auto flags = unit.read_flags(1);
        for (unsigned i = 0; i < lane_count; ++i) {
            const auto value = as_signed(high_s[i]) * 0x10000 + low_s[i];
            const auto bound = as_signed(high_t[i]) * 0x10000 + low_t[i];
            // Chaque borne n'est exacte que du côté du signe de la valeur.
            if (value < 0) check(((flags >> i) & 1U) == (value <= -bound ? 1U : 0U), "sous la borne basse");
            else check(((flags >> (8U + i)) & 1U) == (value >= bound ? 1U : 0U), "au-dessus de la borne haute");
        }
        check(unit.read_flags(0) == 0 && unit.read_flags(2) == 0, "VCL efface VCO et VCE");
    }
    unit.set_vector(1, {5, 0xFFFB, 3, 0xFFFD, 4, 0xFFFC, 0, 0xFFFF});
    unit.set_vector(2, {4, 4, 4, 4, 4, 4, 0, 0});
    unit.execute(mips::vector(0x25, 3, 1, 2)); // VCH seul
    check(unit.vector(3).lanes == Lanes{4, 0xFFFC, 3, 0xFFFD, 4, 0xFFFC, 0, 0}, "VCH borne entre -t et t");
    check(unit.read_flags(1) == 0x51A2U, "les bornes comprises");
    unit.set_vector(1, {5, 0xFFFB, 3, 0xFFFD, 0x8000, 4, 0xFFFC, 0});
    unit.set_vector(2, {4, 4, 4, 4, 4, 4, 4, 4});
    unit.execute(mips::vector(0x26, 3, 1, 2)); // VCR
    check(unit.vector(3).lanes == Lanes{4, 0xFFFB, 3, 0xFFFD, 0xFFFB, 4, 0xFFFC, 0}, "VCR borne à l'inverse bit à bit");
    check(unit.read_flags(1) == 0x2112U, "et note les voies bornées");
}

void inverses_are_close_to_exact() {
    // VRCP : 2^31 / x sur 32 bits ; VRSQ : 2^31 / √x, à une puissance de deux près.
    VectorUnit unit;
    const auto invert = [&](unsigned function, std::uint32_t input) {
        unit.set_vector(1, {static_cast<std::uint16_t>(input >> 16U), static_cast<std::uint16_t>(input), 0, 0, 0, 0, 0, 0});
        unit.execute(mips::vector(function + 2U, 2, 0, 1, 8)); // moitié haute
        unit.execute(mips::vector(function + 1U, 2, 1, 1, 9)); // moitié basse
        unit.execute(mips::vector(function + 2U, 2, 0, 1, 8));
        return (static_cast<std::uint32_t>(unit.vector(2).lanes[0]) << 16U) | unit.vector(2).lanes[1];
    };
    for (std::uint32_t x = 1; x < 0x7FFF0000U; x += 1U + x / 700U) {
        const double exact = std::floor(1073741824.0 / x) * 2.0;
        const double reciprocal = invert(0x30, x);
        if (x < 0x8000) check(std::abs(reciprocal * x / 2147483648.0 - 1.0) < 0.0021, "1/x à 1/512 près");
        else check(std::abs(reciprocal - exact) <= exact / 256.0 + 2.0, "1/x, grands nombres");
        if (x < 0x8000) check(invert(0x30, 0U - x) == ~invert(0x30, x), "l'opposé rend l'inverse bit à bit");
        const double root = invert(0x34, x);
        check(std::abs(root * std::sqrt(static_cast<double>(x)) / 2147483648.0 - 1.0) < 0.0042, "1/√x à 1/256 près");
    }
    check(invert(0x30, 0) == 0x7FFFFFFF && invert(0x34, 0) == 0x7FFFFFFF, "l'inverse de zéro est le plus grand nombre");
    check(invert(0x30, 0xFFFF8000) == 0xFFFF0000U, "l'inverse de -32768 est à part");
    check(invert(0x30, 1) == 0x7FFFC000U && invert(0x30, 0x10000) == 0x7FFFU, "le premier quotient est juste sous un");
}

void division_keeps_a_half_between_instructions() {
    VectorUnit unit;
    const Lanes t{0x0001, 0x0002, 0xFFFF, 4, 5, 6, 7, 8};
    unit.set_vector(1, t);
    unit.execute(mips::vector(0x31, 2, 3, 1, 10)); // VRCPL sans moitié haute : -1 sur 16 bits
    check(unit.vector(2).lanes[3] == 0x3FFF && unit.vector(2).lanes[2] == 0, "seule la voie désignée est écrite");
    check((accumulator(unit)[0] & 0xFFFF) == 0xFFFF, "l'accumulateur reçoit l'opérande");
    unit.execute(mips::vector(0x32, 2, 0, 1, 8)); // moitié haute 1
    check(unit.vector(2).lanes[0] == 0x8000, "VRCPH rend le haut du résultat précédent");
    unit.execute(mips::vector(0x31, 2, 1, 1, 9)); // 0x00010002
    check(unit.vector(2).lanes[1] == 0x7FFF, "puis VRCPL prend 32 bits");
    unit.execute(mips::vector(0x31, 2, 1, 1, 8));
    check(unit.vector(2).lanes[1] == 0xC000, "la moitié haute ne sert qu'une fois");
    unit.execute(mips::vector(0x33, 2, 6, 1, 12)); // VMOV
    check(unit.vector(2).lanes[6] == 5 && unit.vector(2).lanes[5] == 0, "VMOV copie une voie");
    unit.execute(mips::vector(0x33, 2, 4, 1, 3));
    check(unit.vector(2).lanes[4] == 6, "celle de même numéro une fois l'élément appliqué");
}

void macroblock_products_round_to_sixteen() {
    VectorUnit unit;
    unit.set_vector(1, {1, 0xFFFF, 100, 0xFF9C, 0x7FFF, 0x8000, 2, 0xFFE1});
    unit.set_vector(2, {16, 16, 7, 7, 0x7FFF, 0x7FFF, 16, 1});
    unit.execute(mips::vector(0x03, 3, 1, 2)); // VMULQ
    check(unit.vector(3).lanes == Lanes{0, 0, 0x150, 0xFEB0, 0x7FF0, 0x8000, 0x10, 0}, "moitié du produit, multiple de 16, vers zéro");
    unit.execute(mips::vector(0x0B, 3, 0, 0)); // VMACQ
    check(unit.vector(3).lanes == Lanes{0, 0, 0x150, 0xFEB0, 0x7FF0, 0x8000, 0x10, 0}, "un produit impair ne bouge pas");
    unit.set_vector(1, lanes_of(0x40));
    unit.set_vector(2, {1, 0xFFFF, 2, 0xFFFE, 0, 0, 0, 0});
    unit.execute(mips::vector(0x07, 3, 1, 2)); // VMUDH : ±64, ±128
    unit.execute(mips::vector(0x0B, 3, 0, 0));
    check(unit.vector(3).lanes == Lanes{0x10, 0xFFF0, 0x30, 0xFFD0, 0, 0, 0, 0}, "un produit pair se rapproche de zéro");

    // VRNDP et VRNDN n'ajoutent que d'un côté de zéro ; vs impair : 16 bits plus haut.
    unit.set_vector(1, {1, 0xFFFF, 0, 5, 5, 5, 5, 5});
    unit.set_vector(2, lanes_of(1));
    unit.execute(mips::vector(0x07, 3, 1, 2));
    unit.execute(mips::vector(0x02, 3, 1, 2)); // VRNDP
    check(unit.vector(3).lanes == Lanes{2, 0xFFFF, 1, 6, 6, 6, 6, 6}, "VRNDP n'ajoute qu'aux positifs");
    unit.execute(mips::vector(0x0A, 3, 2, 2)); // VRNDN
    check(accumulator(unit)[1] == -0xFFFF && accumulator(unit)[0] == 0x20000, "VRNDN qu'aux négatifs, ici dans les bits bas");
}

void flags_and_lanes_move_to_the_scalar_unit() {
    SignalBench bench;
    bench.vectors.set_vector(1, {0x0123, 0x4567, 0x89AB, 0xCDEF, 0, 0, 0, 0xF1F2});
    bench.unit.set_reg(1, 0x1234ABCD);
    bench.run({mips::mfc2(2, 1, 4), mips::mfc2(3, 1, 1), mips::mfc2(4, 1, 15), mips::mtc2(1, 2, 3), mips::mtc2(1, 2, 15), mips::mtc2(1, 3, 14),
               mips::ctc2(1, 0), mips::ctc2(1, 5), mips::ctc2(1, 3), mips::cfc2(5, 0), mips::cfc2(6, 1), mips::cfc2(7, 2)});
    const auto& unit = bench.unit;
    check(unit.reg(2) == 0xFFFF89ABU && unit.reg(3) == 0x2345 && unit.reg(4) == 0xFFFFF201U, "MFC2 : octet quelconque, signe étendu, en boucle");
    check(bench.vectors.vector(2).lanes == Lanes{0, 0x00AB, 0xCD00, 0, 0, 0, 0, 0x00AB}, "MTC2 : l'octet qui dépasse est perdu");
    check(bench.vectors.vector(3).lanes[7] == 0xABCD, "la dernière voie entière");
    check(unit.reg(5) == 0xFFFFABCDU && unit.reg(6) == 0xFFFFABCDU && unit.reg(7) == 0xCD, "VCO, VCC et VCE");
}

void unused_codes_only_touch_the_accumulator() {
    VectorUnit unit;
    unit.write_flags(0, 0x1234);
    for (const unsigned function : {0x12U, 0x16U, 0x1CU, 0x1FU, 0x2EU, 0x38U, 0x3EU}) {
        unit.set_vector(1, lanes_of(0xFFF0));
        unit.set_vector(2, lanes_of(0x0020));
        unit.set_vector(3, lanes_of(7));
        unit.execute(mips::vector(function, 3, 1, 2));
        check(unit.vector(3).lanes == Lanes{} && (accumulator(unit)[4] & 0xFFFF) == 0x10, "la somme dans l'accumulateur, zéro dans le registre");
    }
    unit.set_vector(3, lanes_of(7));
    unit.execute(mips::vector(0x37, 3, 1, 2));
    unit.execute(mips::vector(0x3F, 3, 1, 2));
    check(unit.vector(3).lanes == lanes_of(7) && unit.read_flags(0) == 0x1234, "VNOP et VNULL ne font rien");
}

} // namespace

int main() {
    try {
        products_follow_a_wide_accumulator();
        element_field_repeats_lanes();
        sums_chain_through_the_carry();
        logic_works_bit_by_bit();
        comparisons_choose_lanes();
        clipping_bounds_wide_numbers();
        inverses_are_close_to_exact();
        division_keeps_a_half_between_instructions();
        macroblock_products_round_to_sixteen();
        flags_and_lanes_move_to_the_scalar_unit();
        unused_codes_only_touch_the_accumulator();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RSP, unité vectorielle : OK\n";
    return 0;
}
