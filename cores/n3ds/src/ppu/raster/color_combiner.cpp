#include "ppu/raster/color_combiner.hpp"

#include <algorithm>
#include <cstring>
#include <span>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::size_t rgb_size = ColorBatch::rgb_size;

// Produit de deux fractions sur 8 bits, arrondi. Tout tient sur 16 bits, ce qui double le
// nombre de composantes calculées à la fois.
[[nodiscard]] std::uint16_t scaled(std::uint32_t product) noexcept {
    const auto rounded = static_cast<std::uint16_t>(product + 128U);
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(rounded + (rounded >> 8U)) >> 8U);
}
[[nodiscard]] std::uint16_t limited(std::uint32_t sum) noexcept {
    const auto value = static_cast<std::int16_t>(sum);
    return static_cast<std::uint16_t>(value < 255 ? value : 255);
}

// `function` rend de -255 à 510, multiplié ensuite par un, deux ou quatre.
template <std::size_t Count, class Function>
void apply(std::uint8_t* output, std::uint8_t shift, Function&& function) noexcept {
    const auto scale = static_cast<std::int16_t>(1 << shift);
    for (std::size_t index = 0; index < Count; ++index) {
        const auto value = static_cast<std::int16_t>(static_cast<std::int16_t>(function(index)) * scale);
        const auto positive = static_cast<std::int16_t>(value > 0 ? value : 0);
        output[index] = static_cast<std::uint8_t>(positive < 255 ? positive : 255);
    }
}
// `function` rend de 0 à 255 : sans échelle, rien ne dépasse.
template <std::size_t Count, class Function>
void apply_fraction(std::uint8_t* output, std::uint8_t shift, Function&& function) noexcept {
    if (shift != 0) return apply<Count>(output, shift, function);
    for (std::size_t index = 0; index < Count; ++index) output[index] = static_cast<std::uint8_t>(function(index));
}

} // namespace

void ColorCombiner::configure(const GpuRegisters& registers) noexcept {
    used_ = 0;
    const auto updates = registers[reg::combiner_buffer] >> 8U;
    const auto mark = [this](const Half& half) {
        for (std::uint32_t number = 0; number < operand_count(half.mode); ++number) used_ |= 1U << half.operands[number].source;
    };
    const auto alike = [](const Half& rgb, const Half& alpha) {
        if (rgb.mode != alpha.mode || rgb.shift != alpha.shift || rgb.mode == Mode::dot3_rgb || rgb.mode == Mode::dot3_rgba) return false;
        for (std::uint32_t number = 0; number < operand_count(rgb.mode); ++number) {
            const auto &color = rgb.operands[number], &single = alpha.operands[number];
            if (color.source != single.source || color.inverted != single.inverted || color.channel != 4 || single.channel != 3) return false;
        }
        return true;
    };
    for (std::uint32_t number = 0; number < stage_count; ++number) {
        auto& stage = stages_[number];
        const auto* config = &registers[reg::combiner(number)];
        const auto mode = [](std::uint32_t value) { return static_cast<Mode>(value > 9U ? 0U : value); };
        stage.rgb.mode = mode(config[2] & 15U);
        stage.alpha.mode = mode(config[2] >> 16U & 15U);
        // Une échelle de trois n'existe pas.
        stage.rgb.shift = static_cast<std::uint8_t>((config[4] & 3U) % 3U);
        stage.alpha.shift = static_cast<std::uint8_t>((config[4] >> 16U & 3U) % 3U);
        for (std::uint32_t place = 0; place < 3; ++place) {
            const auto source = [&](std::uint32_t shift) {
                const auto value = static_cast<std::uint8_t>(config[0] >> (shift + 4U * place) & 15U);
                return value > texture_3 && value < buffer ? std::uint8_t{constant} : value;
            };
            const auto rgb = config[1] >> (4U * place) & 15U;
            constexpr std::array<std::uint8_t, 8> rgb_channels{4, 3, 0, 4, 1, 4, 2, 4};
            stage.rgb.operands[place] = {source(0), rgb_channels[rgb >> 1U], (rgb & 1U) != 0};
            const auto alpha = config[1] >> (12U + 4U * place) & 7U;
            constexpr std::array<std::uint8_t, 4> alpha_channels{3, 0, 1, 2};
            stage.alpha.operands[place] = {source(16), alpha_channels[alpha >> 1U], (alpha & 1U) != 0};
        }
        stage.constant.fill(color_of(config[3]));
        stage.keeps_rgb = number < 4 && (updates >> number & 1U) != 0;
        stage.keeps_alpha = number < 4 && (updates >> (4U + number) & 1U) != 0;
        const auto unchanged = [](const Half& half, std::uint8_t channel) {
            const auto& operand = half.operands[0];
            return half.mode == Mode::replace && half.shift == 0 && operand.source == previous && operand.channel == channel &&
                   !operand.inverted;
        };
        stage.passes = unchanged(stage.rgb, 4) && unchanged(stage.alpha, 3);
        stage.whole = alike(stage.rgb, stage.alpha);
        if (stage.passes) continue;
        mark(stage.rgb);
        mark(stage.alpha);
    }
    // Le premier étage n'a pas de précédent : il voit la couleur du sommet, qui
    // traverse aussi des étages sans effet.
    if (used_ == 0 || uses(previous)) used_ |= 1U << primary;
    reserve_.fill(color_of(registers[reg::combiner_buffer_color]));
    find_grays();
}

// Contours, ombres et masques se calculent en gris, sur une seule composante étendue aux
// trois couleurs : les réglages suffisent à le savoir.
void ColorCombiner::find_grays() noexcept {
    bool follows_gray = false;  // l'étage précédent rend un gris
    for (auto& stage : stages_) {
        if (stage.passes) continue;
        const auto operands = std::span{stage.rgb.operands}.first(operand_count(stage.rgb.mode));
        const auto color = stage.constant.get(0);
        const bool gray = std::ranges::all_of(operands, [&](const Operand& operand) {
            if (operand.channel < 4) return true;
            return operand.source == previous ? follows_gray : operand.source == constant && color.red == color.green && color.red == color.blue;
        });
        const bool scalar_product = stage.rgb.mode == Mode::dot3_rgb || stage.rgb.mode == Mode::dot3_rgba;
        follows_gray = gray || scalar_product;
        stage.gray = gray && !scalar_product;
        if (!stage.gray) continue;
        stage.whole = false;
        for (auto& operand : operands)
            if (operand.channel == 4) operand.channel = 0;
    }
}

// Calcule trois composantes, l'alpha seul ou les quatre, selon `Size`.
template <std::size_t Size, class Colors>
void ColorCombiner::calculate(const Half& half, Colors&& source, std::uint8_t* result) noexcept {
    alignas(16) std::array<std::array<std::uint8_t, Size>, 3> rooms;
    std::array<const std::uint8_t*, 3> values{};
    for (std::uint32_t number = 0; number < operand_count(half.mode); ++number) {
        // Un opérande simple se lit sur place ; les autres se préparent dans `room`.
        const auto& wanted = half.operands[number];
        const ColorBatch& colors = source(wanted.source);
        const auto* read = wanted.channel < 4 ? colors.channel(wanted.channel) : colors.values.data();
        auto* room = rooms[number].data();
        if (wanted.channel < 4 && Size == rgb_size) {
            for (std::size_t copy = 0; copy < 3; ++copy) std::memcpy(room + copy * batch_size, read, batch_size);
            read = room;
        }
        if (wanted.inverted) {
            for (std::size_t index = 0; index < Size; ++index) room[index] = static_cast<std::uint8_t>(~read[index]);
            read = room;
        }
        values[number] = read;
    }
    const auto [a, b, c] = values;
    switch (half.mode) {
    case Mode::replace: return apply_fraction<Size>(result, half.shift, [a](std::size_t i) { return a[i]; });
    case Mode::modulate: return apply_fraction<Size>(result, half.shift, [a, b](std::size_t i) { return scaled(std::uint32_t{a[i]} * b[i]); });
    case Mode::add: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return a[i] + b[i]; });
    case Mode::add_signed: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return a[i] + b[i] - 128; });
    case Mode::interpolate:
        return apply_fraction<Size>(result, half.shift, [a, b, c](std::size_t i) {
            return scaled(std::uint32_t{a[i]} * c[i] + std::uint32_t{b[i]} * (255U - c[i]));
        });
    case Mode::subtract: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return a[i] - b[i]; });
    case Mode::multiply_add:
        return apply_fraction<Size>(result, half.shift, [a, b, c](std::size_t i) { return limited(std::uint32_t{scaled(std::uint32_t{a[i]} * b[i])} + c[i]); });
    case Mode::add_multiply:
        return apply_fraction<Size>(result, half.shift, [a, b, c](std::size_t i) { return scaled(std::uint32_t{limited(std::uint32_t{a[i]} + b[i])} * c[i]); });
    case Mode::dot3_rgb:
    case Mode::dot3_rgba:
        // Produit scalaire de deux vecteurs rangés de -1 à 1 dans des couleurs.
        for (std::size_t index = 0; index < Size; ++index) {
            std::int32_t sum = 0;
            for (std::size_t place = index % batch_size; place < Size; place += batch_size) sum += (2 * a[place] - 255) * (2 * b[place] - 255);
            result[index] = static_cast<std::uint8_t>(std::clamp((sum / 255) << half.shift, 0, 255));
        }
    }
}

void ColorCombiner::combine(const Inputs& inputs, ColorBatch& output) const noexcept {
    std::array<ColorBatch, 2> results;
    std::size_t turn = 0;
    const auto* before = &inputs[primary];
    // La réserve avance d'un étage à la fois : ce qu'un étage y met n'est lu qu'à
    // partir du deuxième étage après lui.
    const bool reserves = uses(buffer);
    ColorBatch reserve, next_reserve;
    if (reserves) reserve = next_reserve = reserve_;
    for (const auto& stage : stages_) {
        if (!stage.passes) {
            const auto source = [&](std::uint8_t number) -> const ColorBatch& {
                switch (number) {
                case buffer: return reserve;
                case constant: return stage.constant;
                case previous: return *before;
                default: return inputs[number];
                }
            };
            auto& after = results[turn];
            if (stage.whole) calculate<4 * batch_size>(stage.rgb, source, after.values.data());
            else {
                if (stage.gray) {
                    calculate<batch_size>(stage.rgb, source, after.channel(0));
                    for (std::size_t channel = 1; channel < 3; ++channel) std::memcpy(after.channel(channel), after.channel(0), batch_size);
                } else calculate<rgb_size>(stage.rgb, source, after.values.data());
                if (stage.rgb.mode == Mode::dot3_rgba) std::memcpy(after.channel(3), after.channel(0), batch_size);
                else calculate<batch_size>(stage.alpha, source, after.channel(3));
            }
            before = &after;
            turn ^= 1U;
        }
        if (!reserves) continue;
        reserve = next_reserve;
        if (stage.keeps_rgb) std::memcpy(next_reserve.values.data(), before->values.data(), rgb_size);
        if (stage.keeps_alpha) std::memcpy(next_reserve.channel(3), before->channel(3), batch_size);
    }
    output = *before;
}

} // namespace ravenemu::n3ds
