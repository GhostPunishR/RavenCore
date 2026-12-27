#include "ppu/raster/color_combiner.hpp"

#include "ppu/raster/nine_bit_color.hpp"
#include "ppu/raster/point_noise.hpp"

#include <algorithm>
#include <cstdlib>

namespace ravenemu::n64 {

namespace {

constexpr unsigned alpha_channel = 3;

// Un facteur, à la différence des autres entrées, est un nombre signé
// ordinaire.
[[nodiscard]] constexpr std::int32_t signed_factor(std::int32_t value) noexcept { return ((value + 0x100) & 0x1FF) - 0x100; }

[[nodiscard]] constexpr std::int16_t combine(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d) noexcept {
    const std::int32_t product = (centered(a) - centered(b)) * signed_factor(c);
    return static_cast<std::int16_t>(centered(((product + 0x80) >> 8) + centered(d)));
}

} // namespace

// Entrées A, B et D de la couleur, et A, B, D de l'alpha : mêmes numéros
// jusqu'à cinq.
ColorCombiner::Input ColorCombiner::color_input(unsigned selector, unsigned channel, Phase phase) noexcept {
    const auto component = static_cast<std::uint8_t>(channel);
    switch (selector) {
    case 0: return {Source::combined, component};
    // Au second cycle, la première texture est déjà partie : le numéro 1 lit la
    // seconde, et le 2 la première du point suivant. En un seul cycle, il n'y a
    // pas de seconde texture : le 2 lit aussi le point suivant.
    case 1: return {phase == Phase::second ? Source::texel1 : Source::texel0, component};
    case 2: return {phase == Phase::first ? Source::texel1 : Source::next_texel0, component};
    case 3: return {Source::constant, static_cast<std::uint8_t>(primitive + channel)};
    case 4: return {Source::shade, component};
    case 5: return {Source::constant, static_cast<std::uint8_t>(environment + channel)};
    case 6: return {Source::constant, one};
    default: return {Source::constant, zero};
    }
}

// Entrée C de la couleur : les mêmes, puis les alphas et les fractions.
ColorCombiner::Input ColorCombiner::factor_input(unsigned selector, unsigned channel, Phase phase) noexcept {
    switch (selector) {
    case 6: return {Source::constant, static_cast<std::uint8_t>(key_scale + channel)};
    case 7: return {Source::combined, alpha_channel};
    case 8:
    case 9:
    case 10:
    case 11:
    case 12: return color_input(selector - 7U, alpha_channel, phase);
    case 13: return {Source::level_fraction, 0};
    case 14: return {Source::constant, primitive_level};
    case 15: return {Source::constant, convert_k5};
    default: return selector < 6 ? color_input(selector, channel, phase) : Input{Source::constant, zero};
    }
}

ColorCombiner::Input ColorCombiner::alpha_factor_input(unsigned selector, Phase phase) noexcept {
    switch (selector) {
    case 0: return {Source::level_fraction, 0};
    case 6: return {Source::constant, primitive_level};
    default: return color_input(selector, alpha_channel, phase);
    }
}

ColorCombiner::Cycle ColorCombiner::build_cycle(const CombineCycle& selectors, Phase phase) noexcept {
    Cycle equations;
    for (unsigned channel = 0; channel < 3; ++channel) {
        Equation& equation = equations[channel];
        equation.a = selectors.color_a == 7 ? Input{Source::noise, 0} : color_input(selectors.color_a, channel, phase);
        equation.b = color_input(selectors.color_b, channel, phase);
        if (selectors.color_b == 6) equation.b = {Source::constant, static_cast<std::uint8_t>(key_center + channel)};
        if (selectors.color_b == 7) equation.b = {Source::constant, convert_k4};
        equation.c = factor_input(selectors.color_c, channel, phase);
        equation.d = color_input(selectors.color_d, channel, phase);
    }
    equations[alpha_channel] = {color_input(selectors.alpha_a, alpha_channel, phase), color_input(selectors.alpha_b, alpha_channel, phase),
                                alpha_factor_input(selectors.alpha_c, phase), color_input(selectors.alpha_d, alpha_channel, phase)};
    return equations;
}

ColorCombiner::Cycle ColorCombiner::first_cycle(const RenderState& state) noexcept {
    // En un cycle, ce sont les réglages du second qui servent.
    return state.modes.cycle_type == CycleType::two_cycles ? build_cycle(state.combine[0], Phase::first) : build_cycle(state.combine[1], Phase::only);
}

bool ColorCombiner::chains_points(const RenderState& state) noexcept {
    return std::ranges::any_of(first_cycle(state), [](const Equation& equation) {
        return equation.a.source == Source::combined || equation.b.source == Source::combined || equation.c.source == Source::combined ||
               equation.d.source == Source::combined;
    });
}

void ColorCombiner::configure(const RenderState& state) noexcept {
    two_cycles_ = state.modes.cycle_type == CycleType::two_cycles;
    chained_ = chains_points(state);
    chroma_key_ = state.modes.chroma_key;
    cycles_[0] = first_cycle(state);
    cycles_[1] = build_cycle(state.combine[1], Phase::second);
    fill_constants(state);
    find_needs();
}

void ColorCombiner::fill_constants(const RenderState& state) noexcept {
    const auto set = [this](unsigned index, std::int32_t value) { constants_[index].fill(static_cast<std::int16_t>(value)); };
    const auto set_color = [&set](unsigned index, const RenderColor& color) {
        set(index, color.red);
        set(index + 1U, color.green);
        set(index + 2U, color.blue);
        set(index + 3U, color.alpha);
    };
    set(zero, 0);
    set(one, 0x100);
    set_color(primitive, state.primitive_color);
    set_color(environment, state.environment_color);
    for (unsigned channel = 0; channel < 3; ++channel) {
        set(key_center + channel, state.key.center[channel]);
        set(key_scale + channel, state.key.scale[channel]);
        key_width_[channel] = static_cast<std::int16_t>(state.key.width[channel]);
    }
    set(convert_k4, state.convert[4]);
    set(convert_k5, state.convert[5]);
    set(primitive_level, state.primitive_level);
}

void ColorCombiner::find_needs() noexcept {
    needs_ = {};
    uses_shade_ = uses_noise_ = false;
    for (unsigned cycle = 0; cycle < (two_cycles_ ? 2U : 1U); ++cycle) {
        for (const auto& equation : cycles_[cycle]) {
            for (const Input input : {equation.a, equation.b, equation.c, equation.d}) {
                needs_.texel0 = needs_.texel0 || input.source == Source::texel0;
                needs_.texel1 = needs_.texel1 || input.source == Source::texel1;
                needs_.next_texel0 = needs_.next_texel0 || input.source == Source::next_texel0;
                needs_.level_fraction = needs_.level_fraction || input.source == Source::level_fraction;
                uses_shade_ = uses_shade_ || input.source == Source::shade;
                uses_noise_ = uses_noise_ || input.source == Source::noise;
            }
        }
    }
}

const std::int16_t* ColorCombiner::lane(Input input, const FragmentBatch& batch, const ColorLanes& previous) const noexcept {
    switch (input.source) {
    case Source::combined: return previous[input.lane].data();
    case Source::texel0: return batch.texel0[input.lane].data();
    case Source::texel1: return batch.texel1[input.lane].data();
    case Source::next_texel0: return batch.next_texel0[input.lane].data();
    case Source::shade: return batch.shade[input.lane].data();
    case Source::level_fraction: return batch.level_fraction.data();
    case Source::noise: return noise_.data();
    default: return constants_[input.lane].data();
    }
}

void ColorCombiner::run_cycle(const Cycle& cycle, const FragmentBatch& batch, const ColorLanes& previous, ColorLanes& out) const noexcept {
    for (unsigned channel = 0; channel < 4; ++channel) {
        const Equation& equation = cycle[channel];
        const std::int16_t* a = lane(equation.a, batch, previous);
        const std::int16_t* b = lane(equation.b, batch, previous);
        const std::int16_t* c = lane(equation.c, batch, previous);
        const std::int16_t* d = lane(equation.d, batch, previous);
        std::int16_t* result = out[channel].data();
        // Un produit nul par construction : D passe tel quel.
        if (a == b || c == constants_[zero].data()) {
            for (std::size_t i = 0; i < batch.count; ++i) result[i] = static_cast<std::int16_t>(centered(d[i]));
            continue;
        }
        for (std::size_t i = 0; i < batch.count; ++i) {
            result[i] = combine(a[i], b[i], c[i], d[i]);
        }
    }
}

// Au premier cycle d'un point, le registre « combiné » contient encore le
// résultat du point précédent : il faut alors les calculer un par un.
void ColorCombiner::run_chained(const FragmentBatch& batch, ColorLanes& result) noexcept {
    ColorLanes before;
    ColorLanes first;
    const auto run_point = [&](const Cycle& cycle, const ColorLanes& previous, std::size_t i, ColorLanes& out) {
        for (unsigned channel = 0; channel < 4; ++channel) {
            const Equation& equation = cycle[channel];
            out[channel][i] = combine(lane(equation.a, batch, previous)[i], lane(equation.b, batch, previous)[i],
                                      lane(equation.c, batch, previous)[i], lane(equation.d, batch, previous)[i]);
        }
    };
    for (std::size_t i = 0; i < batch.count; ++i) {
        for (unsigned channel = 0; channel < 4; ++channel) before[channel][i] = last_[channel];
        run_point(cycles_[0], before, i, two_cycles_ ? first : result);
        if (two_cycles_) run_point(cycles_[1], first, i, result);
        for (unsigned channel = 0; channel < 4; ++channel) last_[channel] = result[channel][i];
    }
}

// Incrustation : l'alpha dit à quelle distance de la couleur clé on se trouve.
void ColorCombiner::apply_key(const ColorLanes& raw, std::size_t count, ColorLanes& out) const noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        std::int32_t alpha = 0xFF;
        for (unsigned channel = 0; channel < 3; ++channel) {
            alpha = std::min(alpha, key_width_[channel] - std::abs(std::int32_t{raw[channel][i]}));
        }
        out[alpha_channel][i] = static_cast<std::int16_t>(std::max(alpha, 0));
    }
}

void ColorCombiner::run(FragmentBatch& batch) noexcept {
    static constexpr ColorLanes nothing{};
    if (uses_noise_) {
        for (std::size_t i = 0; i < batch.count; ++i) noise_[i] = static_cast<std::int16_t>(NoiseBits::color(batch.noise[i]));
    }
    ColorLanes result;
    if (chained_) {
        run_chained(batch, result);
    } else if (two_cycles_) {
        ColorLanes first;
        run_cycle(cycles_[0], batch, nothing, first);
        run_cycle(cycles_[1], batch, first, result);
    } else {
        run_cycle(cycles_[0], batch, nothing, result);
    }
    for (unsigned channel = 0; channel < 4; ++channel) {
        for (std::size_t i = 0; i < batch.count; ++i) {
            batch.combined[channel][i] = std::clamp<std::int16_t>(result[channel][i], 0, 0xFF);
        }
    }
    if (chroma_key_) apply_key(result, batch.count, batch.combined);
}

} // namespace ravenemu::n64
