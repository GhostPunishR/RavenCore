#include "ppu/geometry/shader_batch.hpp"

#include "check.hpp"
#include "gpu_lists.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <random>

/** Programme de sommets exécuté pour plusieurs sommets à la fois : les mêmes résultats qu'un par un. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

constexpr auto lanes = ShaderBatch::lanes;
constexpr float infinity = std::numeric_limits<float>::infinity();
constexpr float nan = std::numeric_limits<float>::quiet_NaN();

struct Batch {
    ShaderUnit unit;
    ShaderBatch batch{unit};

    Batch() {
        for (std::uint32_t index = 0; index < ShaderUnit::constant_count; ++index) unit.constant(index) = {static_cast<float>(index), 1, 0, 0};
        unit.write_descriptor(0, shader::descriptor());
        batch.begin();
    }
    bool run(std::initializer_list<std::uint32_t> code, std::size_t count = lanes) {
        std::uint32_t address = 0;
        for (const auto word : code) unit.write_code(address++, word);
        return batch.run(0, count);
    }
};

constexpr auto nop = 0x21U << 26U;
// CMP : drapeau x = a.x < b.x, drapeau y = a.y < b.y
constexpr std::uint32_t less(std::uint32_t a, std::uint32_t b) { return 0x2eU << 26U | 2U << 24U | 2U << 21U | a << 12U | b << 7U; }
constexpr std::uint32_t if_x = 0b1010;  // le seul drapeau x, attendu vrai

void split_test() {
    // Les sommets 0 à 5 prennent une branche, les autres la seconde ; tous se retrouvent
    // après elles, et chacun garde son compte d'instructions.
    Batch batch;
    for (std::size_t lane = 0; lane < lanes; ++lane) batch.batch.load(0, lane, {static_cast<float>(lane), 0, 0, 0});
    batch.batch.load(1, 0, {6, 0, 0, 0});
    for (std::size_t lane = 1; lane < lanes; ++lane) batch.batch.load(1, lane, {6, 0, 0, 0});
    const auto set = [](std::uint32_t value) { return shader::operation(shader::move, 0, shader::constant + value); };
    check(batch.run({less(0, 1), shader::flow(0x28, 4, 1, if_x), set(10), nop, set(20), shader::operation(shader::move, 1, shader::constant + 30U), shader::end}),
          "lot accepté");
    for (std::size_t lane = 0; lane < lanes; ++lane) {
        check(batch.batch.output(0, 0)[lane] == (lane < 6 ? 10.0F : 20.0F) && batch.batch.output(1, 0)[lane] == 30.0F, "chacun sa branche");
        check(batch.batch.instructions(lane) == (lane < 6 ? 6U : 5U), "instructions de chacun");
    }
}

void address_test() {
    // c[10 + a0.x] : un décalage par sommet, et zéro au-delà des constantes.
    Batch batch;
    for (std::size_t lane = 0; lane < lanes; ++lane) batch.batch.load(0, lane, {static_cast<float>(lane) * 10.0F, 0, 0, 0});
    check(batch.run({shader::operation(shader::move_address, 0, 0), shader::operation(shader::move, 0, shader::constant + 10U, 0, 0, 1), shader::end}), "lot accepté");
    for (std::size_t lane = 0; lane < lanes; ++lane) {
        const auto index = 10U + 10U * lane;
        check(batch.batch.output(0, 0)[lane] == (index < ShaderUnit::constant_count ? static_cast<float>(index) : 0.0F), "constante de chacun");
    }
}

void limit_test() {
    Batch batch;
    batch.unit.booleans = 1;
    check(!batch.run({shader::flow(0x2d, 0), shader::end}), "un programme sans fin est refusé");
    // Un seul sommet qui ne finit pas suffit.
    for (std::size_t lane = 0; lane < lanes; ++lane) batch.batch.load(0, lane, {lane == 7 ? -1.0F : 1.0F, 0, 0, 0});
    check(!batch.run({less(0, shader::temporary), shader::flow(0x2c, 1, 0, if_x), shader::end}), "même pour un seul sommet");
    check(batch.run({shader::operation(shader::move, 0, 0), shader::end}, 3) && batch.batch.output(0, 0)[2] == 1.0F, "le lot suivant repart de zéro");
}

// Programmes, constantes et sommets au hasard, comparés à une unité remise à zéro avant
// chaque sommet.
struct Random {
    std::mt19937 generator{20270102};

    std::uint32_t below(std::uint32_t limit) { return static_cast<std::uint32_t>(generator()) % limit; }
    float value() {
        constexpr std::array special{0.0F, -0.0F, 1.0F, infinity, -infinity, nan};
        if (below(12) == 0) return special[below(special.size())];
        return static_cast<float>(static_cast<std::int32_t>(below(2001)) - 1000) / 64.0F;
    }
    Vector4 vector() { return {value(), value(), value(), value()}; }
    std::uint32_t instruction(std::uint32_t address, std::uint32_t length) {
        constexpr std::array<std::uint8_t, 28> calculations{0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d,
                                                            0x0e, 0x0f, 0x12, 0x12, 0x13, 0x18, 0x19, 0x1a, 0x1b, 0x2e, 0x2e, 0x2e, 0x30, 0x38};
        constexpr std::array<std::uint8_t, 12> flow{0x20, 0x23, 0x24, 0x25, 0x25, 0x26, 0x27, 0x28, 0x28, 0x28, 0x29, 0x2c};
        if (below(100) < 75) return std::uint32_t{calculations[below(calculations.size())]} << 26U | (generator() & 0x03ff'ffffU);
        // Rarement en arrière : le programme n'en finirait plus.
        const auto target = below(40) == 0 ? below(length) : std::min(address + 1U + below(8), length);
        return std::uint32_t{flow[below(flow.size())]} << 26U | (generator() & 0x03c0'0000U) | target << 10U | below(6);
    }
};

[[nodiscard]] bool same(float a, float b) noexcept { return a == b || (a != a && b != b); }

void random_test() {
    Random random;
    std::uint32_t accepted = 0, split = 0;
    for (std::uint32_t round = 0; round < 1000; ++round) {
        Batch batch;
        const auto length = 4 + random.below(36);
        for (std::uint32_t address = 0; address < length; ++address) batch.unit.write_code(address, random.instruction(address, length));
        batch.unit.write_code(length, shader::end);
        for (std::uint32_t index = 0; index < 128; ++index) batch.unit.write_descriptor(index, static_cast<std::uint32_t>(random.generator()));
        for (std::uint32_t index = 0; index < ShaderUnit::constant_count; ++index) batch.unit.constant(index) = random.vector();
        for (auto& loop : batch.unit.integers) loop = {static_cast<std::uint8_t>(random.below(5)), static_cast<std::uint8_t>(random.below(20)), static_cast<std::uint8_t>(random.below(4))};
        batch.unit.booleans = random.below(1U << 16U);
        const auto count = 1 + random.below(lanes);
        std::array<std::array<Vector4, 16>, lanes> inputs;
        for (std::uint32_t lane = 0; lane < count; ++lane)
            for (std::uint32_t input = 0; input < 16; ++input) batch.batch.load(input, lane, inputs[lane][input] = random.vector());

        const bool done = batch.batch.run(0, count);
        accepted += done ? 1U : 0U;
        bool refused = false, differs = false;
        for (std::uint32_t lane = 0; lane < count; ++lane) {
            batch.unit.clear_registers();
            for (std::uint32_t input = 0; input < 16; ++input) batch.unit.input(input) = inputs[lane][input];
            const auto instructions = batch.unit.run(0, 1U << 15U);
            refused |= instructions >= 1U << 14U;
            if (!done) continue;
            check(instructions == batch.batch.instructions(lane), "même nombre d'instructions");
            differs |= instructions != batch.batch.instructions(0);
            for (std::uint32_t output = 0; output < 16; ++output)
                for (std::uint32_t component = 0; component < 4; ++component)
                    check(same(batch.unit.outputs()[output][component], batch.batch.output(output, component)[lane]), "mêmes sorties");
        }
        check(done != refused, "seuls les programmes trop longs sont refusés");
        split += differs ? 1U : 0U;
    }
    check(accepted > 700 && split > 100, "programmes variés");
}

} // namespace

int main() {
    split_test();
    address_test();
    limit_test();
    random_test();
}
