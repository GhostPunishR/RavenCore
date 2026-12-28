#include "check.hpp"
#include "gpu_lists.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

/** Texture procédurale : répétitions, formes, tables de couleurs, niveaux et bruit. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

struct Pattern {
    std::uint32_t shape{};    // premier registre : répétitions, formes, décalages
    std::uint32_t filter{1};  // linéaire
    std::uint32_t width{2};
    std::uint32_t levels{};   // du premier au dernier niveau
    CommandList list;
    Drawing drawing;

    Pattern() {
        // Formes vers couleurs : identité. Couleurs : du noir au blanc.
        table(2, [](std::uint32_t index) { return index * 32U | 32U << 12U; });
        colors(0, {0xff00'0000, 0xffff'ffff});
    }
    template <class Value>
    void table(std::uint32_t number, Value&& value) {
        std::array<std::uint32_t, 128> values{};
        for (std::uint32_t index = 0; index < values.size(); ++index) values[index] = value(index);
        list.write(reg::procedural_index, number << 8U).burst(reg::procedural_data, values, false);
    }
    void colors(std::uint32_t first, std::vector<std::uint32_t> values) {
        list.write(reg::procedural_index, 4U << 8U | first).burst(reg::procedural_data, values, false);
        std::vector<std::uint32_t> differences(values.size());
        for (std::size_t index = 0; index + 1U < values.size(); ++index)
            for (unsigned shift = 0; shift < 32; shift += 8) {
                const auto change = (static_cast<int>(values[index + 1U] >> shift & 0xffU) - static_cast<int>(values[index] >> shift & 0xffU)) / 2;
                differences[index] |= (static_cast<std::uint32_t>(change) & 0xffU) << shift;
            }
        list.write(reg::procedural_index, 5U << 8U | first).burst(reg::procedural_data, differences, false);
    }
    // Couvre l'image, u de `low` à `high` de gauche à droite et v de bas en haut.
    void draw(float low, float high) {
        list.write(reg::output_map + 1U, 0x1f1f'0d0c).write(reg::texture_config, 1U << 10U);
        list.write(reg::procedural, shape).write(reg::procedural + 4U, filter | levels << 7U | width << 11U);
        list.write(reg::procedural + 5U, 0xe0c0'8000).write(reg::procedural + 6U, 0xfefc'f8f0);
        Drawing::combiner(list, 0, 0x0006'0006, 0, 0);
        const std::array corners{PlainVertex{{-1, -1, -0.5F, 1}, {low, low, 0, 0}}, PlainVertex{{1, -1, -0.5F, 1}, {high, low, 0, 0}},
                                 PlainVertex{{-1, 1, -0.5F, 1}, {low, high, 0, 0}}, PlainVertex{{1, 1, -0.5F, 1}, {high, high, 0, 0}}};
        drawing.draw(corners, std::exchange(list, {}), 1);
    }
    int light(std::uint32_t x, std::uint32_t y = 0) { return drawing.pixel(x, y).red; }
};

bool near(int value, float target) { return std::abs(value - static_cast<int>(target * 255.0F)) <= 3; }

void clamp_test() {
    // u de -2 à 2 sur 64 pixels ; les pixels 8, 40, 52 et 60 sont près de -1,5, 0,5, 1,25 et 1,75.
    const auto row = [](std::uint32_t clamp) {
        Pattern pattern;
        pattern.shape = clamp | clamp << 3U;
        pattern.draw(-2, 2);
        return std::array{pattern.light(7), pattern.light(39), pattern.light(51), pattern.light(59)};
    };
    const auto matches = [](const std::array<int, 4>& found, std::array<float, 4> wanted) {
        return std::ranges::equal(found, wanted, near);
    };
    check(matches(row(0), {0, 0.469F, 0, 0}), "zéro au-delà de un");
    check(matches(row(1), {1, 0.469F, 1, 1}), "bord prolongé");
    check(matches(row(2), {0.531F, 0.469F, 0.219F, 0.719F}), "répétition symétrique");
    check(matches(row(3), {0.469F, 0.469F, 0.781F, 0.281F}), "répétition en miroir");
    check(matches(row(4), {1, 0, 1, 1}), "créneau");
}

void shape_test() {
    // u vaut environ un quart, v environ trois quarts.
    const auto value = [](std::uint32_t shape) {
        Pattern pattern;
        pattern.shape = 1U | 1U << 3U | shape << 6U;
        pattern.draw(0, 1);
        return pattern.light(16, 48);
    };
    constexpr float u = 16.5F / 64, v = 48.5F / 64;
    check(near(value(0), u) && near(value(1), u * u) && near(value(2), v) && near(value(3), v * v), "une coordonnée");
    check(near(value(4), (u + v) / 2) && near(value(5), (u * u + v * v) / 2) && near(value(6), 0.8004F), "somme et rayon");
    check(near(value(7), u) && near(value(8), v), "minimum et maximum");
}

void shift_test() {
    // Une rangée sur deux avance d'une demi-période, comme des briques.
    Pattern pattern;
    pattern.shape = 2U | 2U << 3U | 1U << 16U;
    pattern.draw(0, 2);
    check(near(pattern.light(4, 8), 0.1406F) && near(pattern.light(4, 40), 0.6406F), "rangées impaires décalées");
}

void color_test() {
    // Quatre couleurs : proche ou mélangé.
    Pattern nearest;
    nearest.filter = 0;
    nearest.width = 4;
    nearest.shape = 1U | 1U << 3U;
    nearest.colors(0, {0xff00'0011, 0xff00'0022, 0xff00'0033, 0xff00'0044});
    nearest.draw(0, 1);
    check(nearest.light(5) == 0x11 && nearest.light(20) == 0x22 && nearest.light(40) == 0x33 && nearest.light(60) == 0x44, "couleur la plus proche");
    // Alpha calculé à part.
    Pattern separate;
    separate.shape = 1U | 1U << 3U | 2U << 10U | 1U << 14U;
    separate.table(3, [](std::uint32_t index) { return (127U - index) * 32U | (0x1000U - 32U) << 12U; });
    separate.draw(0, 1);
    const auto color = separate.drawing.pixel(16, 48);
    check(near(color.red, 16.5F / 64) && near(color.alpha, 1 - 48.5F / 64), "alpha séparé");
}

void level_test() {
    // Niveau 0 rouge clair, niveau 1 sombre, choisis selon la taille du motif.
    const auto drawn = [](std::uint32_t filter, float high) {
        Pattern pattern;
        pattern.filter = filter;
        pattern.width = 64;
        pattern.levels = 1;
        pattern.shape = 2U | 2U << 3U;
        pattern.colors(0, std::vector<std::uint32_t>(64, 0xff00'00c8));
        pattern.colors(0x80, std::vector<std::uint32_t>(32, 0xff00'0064));
        pattern.draw(0, high);
        return pattern.light(20, 20);
    };
    check(drawn(3, 1) == 200 && drawn(3, 4) == 100 && drawn(1, 4) == 200, "niveau choisi");
    check(std::abs(drawn(5, 1.4142135F) - 150) <= 2, "deux niveaux mélangés");
}

void noise_test() {
    const auto drawn = [](std::uint32_t amplitude) {
        Pattern pattern;
        pattern.shape = 1U | 1U << 3U | 1U << 15U;
        pattern.table(0, [](std::uint32_t index) { return index * 32U | 32U << 12U; });
        pattern.list.write(reg::procedural + 1U, amplitude).write(reg::procedural + 2U, amplitude).write(reg::procedural + 3U, 0x4800'4800);
        pattern.draw(0, 1);
        std::array<int, 64> row{};
        for (std::uint32_t x = 0; x < 64; ++x) row[x] = pattern.light(x, 20);
        return row;
    };
    const auto still = drawn(0), moved = drawn(0x200);  // un huitième
    int largest = 0;
    for (std::size_t x = 0; x < still.size(); ++x) largest = std::max(largest, std::abs(still[x] - moved[x]));
    check(largest > 4 && largest <= 33, "bruit dans son amplitude");
    check(moved == drawn(0x200), "bruit reproductible");
}

} // namespace

int main() {
    clamp_test();
    shape_test();
    shift_test();
    color_test();
    level_test();
    noise_test();
}
