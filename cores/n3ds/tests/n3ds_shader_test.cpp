#include "ppu/geometry/shader_unit.hpp"
#include "ppu/small_float.hpp"

#include "check.hpp"
#include "gpu_lists.hpp"

#include <cmath>
#include <initializer_list>
#include <limits>
#include <vector>

/** Processeur des programmes de sommets : calculs, opérandes, déroulement et sommets émis. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr float infinity = std::numeric_limits<float>::infinity();
constexpr std::uint32_t none = 15;  // descripteur qui n'écrit rien

struct Unit {
    ShaderUnit unit;

    Unit() {
        unit.write_descriptor(0, shader::descriptor());
        unit.write_descriptor(1, shader::descriptor(8));                                      // x seul
        unit.write_descriptor(2, shader::descriptor(15, 0b11'10'01'00, shader::xyzw, shader::xyzw, 1));  // -a.wzyx
        unit.write_descriptor(none, shader::descriptor(0));
    }
    std::uint32_t run(std::initializer_list<std::uint32_t> code, std::uint32_t limit = 1000, EmissionTarget* target = nullptr) {
        std::uint32_t address = 0;
        for (const auto word : code) unit.write_code(address++, word);
        return unit.run(0, limit, target);
    }
    // Une seule opération sur v0 et v1.
    Vector4 calculate(std::uint32_t code, Vector4 a, Vector4 b = {}, std::uint32_t description = 0) {
        unit.input(0) = a;
        unit.input(1) = b;
        run({shader::operation(code, 0, 0, 1, description), shader::end});
        return unit.outputs()[0];
    }
};

void short_float_test() {
    check(float24(0x3f'0000) == 1.0F && float24(0xbf'8000) == -1.5F && float24(0x80'0000) == 0.0F, "flottants de 24 bits");
    check(float16(0x3c00) == 1.0F && float16(0xc000) == -2.0F && float20(0x3'f800) == 1.5F, "flottants de 16 et 20 bits");
    check(float24(0x7f'0000) == infinity && std::isnan(float24(0x7f'0001)), "infini et NaN");
    check(float24(0x00'8000) == 0.0F, "un nombre dénormalisé vaut zéro");
    check(float24(to_float24(-0.375F)) == -0.375F, "aller et retour");
}

void arithmetic_test() {
    Unit unit;
    const Vector4 a{1, 2, 3, 4}, b{5, -6, 7, 0.5F};
    check(unit.calculate(0, a, b) == Vector4{6, -4, 10, 4.5F}, "ADD");
    check(unit.calculate(1, a, b) == Vector4{14, 14, 14, 14}, "DP3");
    check(unit.calculate(2, a, b) == Vector4{16, 16, 16, 16}, "DP4");
    check(unit.calculate(3, a, b) == Vector4{14.5F, 14.5F, 14.5F, 14.5F}, "DPH");
    check(unit.calculate(4, a, b) == Vector4{1, -12, 3, 0.5F}, "DST");
    check(unit.calculate(5, {3, 0, 0, 0}) == Vector4{8, 8, 8, 8} && unit.calculate(6, {8, 0, 0, 0}) == Vector4{3, 3, 3, 3}, "EX2 et LG2");
    check(unit.calculate(8, a, b) == Vector4{5, -12, 21, 2}, "MUL");
    check(unit.calculate(9, a, b) == Vector4{0, 1, 0, 1} && unit.calculate(10, a, b) == Vector4{1, 0, 1, 0}, "SGE et SLT");
    check(unit.calculate(11, {1.5F, -1.5F, 2, -0.25F}) == Vector4{1, -2, 2, -1}, "FLR");
    check(unit.calculate(12, a, b) == Vector4{5, 2, 7, 4} && unit.calculate(13, a, b) == Vector4{1, -6, 3, 0.5F}, "MAX et MIN");
    check(unit.calculate(14, {4, 0, 0, 0}) == Vector4{0.25F, 0.25F, 0.25F, 0.25F}, "RCP");
    check(unit.calculate(15, {16, 0, 0, 0}) == Vector4{0.25F, 0.25F, 0.25F, 0.25F}, "RSQ");
}

void special_value_test() {
    Unit unit;
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    check(unit.calculate(8, {infinity, 0, -infinity, 1}, {0, infinity, 2, infinity}) == Vector4{0, 0, -infinity, infinity}, "zéro fois l'infini fait zéro");
    check(std::isnan(unit.calculate(8, {nan, 0, 0, 0}, {0, 0, 0, 0})[0]), "un NaN reste un NaN");
    check(unit.calculate(14, {-0.0F, 0, 0, 0})[0] == infinity && unit.calculate(15, {-0.0F, 0, 0, 0})[0] == infinity, "inverse de zéro");
    // Une comparaison avec un NaN échoue et rend le second opérande.
    check(unit.calculate(12, {nan, 1, 0, 0}, {1, nan, 0, 0})[0] == 1.0F && std::isnan(unit.calculate(12, {nan, 1, 0, 0}, {1, nan, 0, 0})[1]), "MAX d'un NaN");
}

void operand_test() {
    Unit unit;
    check(unit.calculate(shader::move, {1, 2, 3, 4}, {}, 2) == Vector4{-4, -3, -2, -1}, "ordre et signe des composantes");
    unit.calculate(shader::move, {0, 0, 0, 0});
    check(unit.calculate(shader::move, {9, 9, 9, 9}, {}, 1) == Vector4{9, 0, 0, 0}, "masque d'écriture");

    // MAD, ses deux formes : la constante est le deuxième ou le troisième opérande.
    unit.unit.input(0) = {1, 2, 3, 4};
    unit.unit.input(1) = {10, 10, 10, 10};
    unit.unit.constant(5) = {2, 2, 2, 0.5F};
    unit.run({0x38U << 26U | 1U << 10U << 0U | (shader::constant + 5U) << 10U | 1U << 5U, shader::end});
    check(unit.unit.outputs()[0] == Vector4{12, 14, 16, 12}, "MAD");
    unit.run({0x30U << 26U | 0U << 17U | 1U << 12U | (shader::constant + 5U) << 5U, shader::end});
    check(unit.unit.outputs()[0] == Vector4{12, 22, 32, 40.5F}, "MADI");

    // SLT inversée : la constante est le second opérande.
    unit.run({0x1bU << 26U | 0U << 14U | (shader::constant + 5U) << 7U, shader::end});
    check(unit.unit.outputs()[0] == Vector4{1, 0, 0, 0}, "SLTI");
}

void address_test() {
    Unit unit;
    for (std::uint32_t index = 0; index < 96; ++index) unit.unit.constant(index) = {static_cast<float>(index), 0, 0, 0};
    unit.unit.input(0) = {3.75F, -2.5F, 0, 0};
    unit.unit.input(1) = {200, 0, 0, 0};
    const auto constant = [](std::uint32_t destination, std::uint32_t relative) {
        return shader::operation(shader::move, destination, shader::constant + 10U, 0, 0, relative);
    };
    unit.run({shader::operation(shader::move_address, 0, 0), constant(0, 1), constant(1, 2), constant(2, 0), shader::end});
    const auto& outputs = unit.unit.outputs();
    check(outputs[0][0] == 13 && outputs[1][0] == 8 && outputs[2][0] == 10, "décalages a0, arrondis vers zéro");
    unit.run({shader::operation(shader::move_address, 0, 1), constant(0, 1), shader::end});
    check(outputs[0] == Vector4{}, "au-delà des constantes, zéro");
}

// Ajoute un à r0.x ; r0 part de zéro à chaque programme.
constexpr std::uint32_t clear = shader::operation(shader::move, shader::temporary, 15);
constexpr std::uint32_t count = shader::operation(shader::add, shader::temporary, shader::temporary, 14, 1);
constexpr std::uint32_t show = shader::operation(shader::move, 0, shader::temporary);

struct Counter : Unit {
    Counter() {
        unit.input(14) = {1, 1, 1, 1};
        unit.input(15) = {0, 0, 0, 0};
    }
    float counted(std::initializer_list<std::uint32_t> code) {
        run(code);
        return unit.outputs()[0][0];
    }
};

void branch_test() {
    Counter counter;
    // CALL 5, une instruction, deux fois
    check(counter.counted({clear, shader::flow(0x24, 5, 1), shader::flow(0x24, 5, 1), show, shader::end, count}) == 2, "CALL");
    // IFU b0 : une instruction, sinon deux
    const auto choose = [&](std::uint32_t booleans) {
        counter.unit.booleans = booleans;
        return counter.counted({clear, shader::flow(0x27, 3, 2), count, count, count, show, shader::end});
    };
    check(choose(1) == 1 && choose(0) == 2, "IFU");
    // JMPU b1, puis inversé
    counter.unit.booleans = 2;
    check(counter.counted({clear, shader::flow(0x2d, 3, 0, 1), count, count, show, shader::end}) == 1, "JMPU");
    check(counter.counted({clear, shader::flow(0x2d, 3, 1, 1), count, count, show, shader::end}) == 2, "JMPU inversé");
    // CMP v14, v15 : x « supérieur », y « égal »
    const auto compare = 0x2eU << 26U | 4U << 24U | 0U << 21U | 14U << 12U | 15U << 7U;
    const auto conditional = [&](std::uint32_t options) {
        return counter.counted({clear, compare, shader::flow(0x2c, 4, 0, options), count, count, show, shader::end}) == 1;
    };
    // Bits 0 et 1 : façon de réunir ; bit 2 : valeur attendue de y ; bit 3 : de x
    check(conditional(0b1100) && conditional(0b1001) && conditional(0b1010) && conditional(0b0011), "conditions remplies");
    check(!conditional(0b0100) && !conditional(0b1101) && !conditional(0b0010) && !conditional(0b0111), "conditions manquées");
}

void loop_test() {
    Counter counter;
    counter.unit.integers[2] = {4, 7, 2};  // cinq tours, le compteur part de 7 par pas de 2
    for (std::uint32_t index = 0; index < 96; ++index) counter.unit.constant(index) = {static_cast<float>(index), 0, 0, 0};
    const auto indexed = shader::operation(shader::move, 1, shader::constant, 0, 0, 3);
    check(counter.counted({clear, shader::flow(0x29, 3, 0, 2), count, indexed, show, shader::end}) == 5, "LOOP");
    check(counter.unit.outputs()[1][0] == 15, "compteur de boucle");
    // BREAKC quand r0.x atteint 3
    counter.unit.constant(0) = {3, 3, 3, 3};
    const auto compare = 0x2eU << 26U | 0U << 24U | 0U << 21U | shader::constant << 12U | shader::temporary << 7U;
    check(counter.counted({clear, shader::flow(0x29, 5, 0, 2), count, compare, shader::flow(0x23, 0, 0, 0b1010), 0x21U << 26U, show, shader::end}) == 3, "BREAKC");
    // Une boucle dans une fonction appelée par une boucle. Deux blocs ne peuvent pas finir
    // au même endroit : chaque pile se compare à l'adresse d'origine, d'où les NOP.
    constexpr auto nop = 0x21U << 26U;
    counter.unit.integers[0] = {1, 0, 0};
    check(counter.counted({clear, shader::flow(0x29, 3, 0, 0), shader::flow(0x24, 6, 3), nop, show, shader::end, shader::flow(0x29, 7, 0, 2), count, nop}) == 10, "boucles imbriquées");
    check(counter.counted({clear, shader::flow(0x29, 2, 0, 0), shader::flow(0x24, 5, 1), show, shader::end, count}) == 1, "appel en fin de boucle");
}

void limit_test() {
    Unit unit;
    unit.unit.booleans = 1;
    check(unit.run({shader::flow(0x2d, 0)}, 500) == 500, "une boucle sans fin s'arrête à la limite");
    check(unit.run({shader::flow(0x24, 0, 100)}, 500) == 500, "des appels sans fin aussi");
    ShaderUnit empty;
    check(empty.run(4000, 100'000) <= 100'000, "un programme vide se termine");
}

void emission_test() {
    struct Target final : EmissionTarget {
        std::vector<Emission> emissions;
        std::vector<float> values;
        void emit(const ShaderOutputs& outputs, Emission emission) override {
            emissions.push_back(emission);
            values.push_back(outputs[0][0]);
        }
    } target;
    Unit unit;
    unit.unit.input(0) = {1, 0, 0, 0};
    unit.unit.input(1) = {2, 0, 0, 0};
    constexpr auto emit = 0x2aU << 26U;
    unit.run({0x2bU << 26U | 1U << 24U, shader::operation(shader::move, 0, 0), emit, 0x2bU << 26U | 2U << 24U | 3U << 22U,
              shader::operation(shader::move, 0, 1), emit, shader::end},
             100, &target);
    check(target.values == std::vector<float>{1, 2} && target.emissions[0].vertex == 1 && !target.emissions[0].primitive &&
              target.emissions[1].vertex == 2 && target.emissions[1].primitive && target.emissions[1].reversed,
          "EMIT et SETEMIT");
}

} // namespace

int main() {
    short_float_test();
    arithmetic_test();
    special_value_test();
    operand_test();
    address_test();
    branch_test();
    loop_test();
    limit_test();
    emission_test();
}
