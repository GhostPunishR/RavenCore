#include "ppu/raster/color_combiner.hpp"

#include <algorithm>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::size_t rgb_size = ColorBatch::rgb_size;

template <std::size_t Count, class Function>
void apply(std::uint8_t* output, std::uint8_t shift, Function&& function) noexcept {
    for (std::size_t index = 0; index < Count; ++index)
        output[index] = static_cast<std::uint8_t>(std::clamp(static_cast<std::int32_t>(function(index)) << shift, 0, 255));
}

} // namespace

void ColorCombiner::configure(const GpuRegisters& registers) noexcept {
    used_ = 0;
    const auto updates = registers[reg::combiner_buffer] >> 8U;
    const auto mark = [this](const Half& half) {
        for (std::uint32_t number = 0; number < operand_count(half.mode); ++number) used_ |= 1U << half.operands[number].source;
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
        if (stage.passes) continue;
        mark(stage.rgb);
        mark(stage.alpha);
    }
    // Le premier étage n'a pas de précédent : il voit la couleur du sommet, qui
    // traverse aussi des étages sans effet.
    if (used_ == 0 || uses(previous)) used_ |= 1U << primary;
    reserve_.fill(color_of(registers[reg::combiner_buffer_color]));
}

void ColorCombiner::combine(const Inputs& inputs, ColorBatch& output) const noexcept {
    ColorBatch before = inputs[primary];
    // La réserve avance d'un étage à la fois : ce qu'un étage y met n'est lu qu'à
    // partir du deuxième étage après lui.
    ColorBatch reserve = reserve_, next_reserve = reserve_;
    for (const auto& stage : stages_) {
        const auto source = [&](std::uint8_t number) -> const ColorBatch& {
            switch (number) {
            case buffer: return reserve;
            case constant: return stage.constant;
            case previous: return before;
            default: return inputs[number];
            }
        };
        // Un opérande simple se lit sur place ; les autres se préparent dans `room`.
        const auto operand = [&](const Operand& wanted, std::size_t size, std::uint8_t* room) -> const std::uint8_t* {
            const auto& colors = source(wanted.source);
            const auto* values = wanted.channel < 4 ? colors.channel(wanted.channel) : colors.values.data();
            const std::uint8_t flip = wanted.inverted ? 255 : 0;
            if (wanted.channel < 4 && size == rgb_size) {
                for (std::size_t copy = 0; copy < 3; ++copy)
                    for (std::size_t index = 0; index < batch_size; ++index)
                        room[copy * batch_size + index] = static_cast<std::uint8_t>(values[index] ^ flip);
                return room;
            }
            if (flip == 0) return values;
            for (std::size_t index = 0; index < size; ++index) room[index] = static_cast<std::uint8_t>(values[index] ^ flip);
            return room;
        };
        const auto calculate = [&]<std::size_t Size>(const Half& half, std::uint8_t* result) {
            alignas(16) std::array<std::array<std::uint8_t, Size>, 3> rooms;
            std::array<const std::uint8_t*, 3> values{};
            for (std::uint32_t number = 0; number < operand_count(half.mode); ++number)
                values[number] = operand(half.operands[number], Size, rooms[number].data());
            const auto [a, b, c] = values;
            switch (half.mode) {
            case Mode::replace: return apply<Size>(result, half.shift, [a](std::size_t i) { return a[i]; });
            case Mode::modulate: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return scale_byte(std::uint32_t{a[i]} * b[i]); });
            case Mode::add: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return a[i] + b[i]; });
            case Mode::add_signed: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return a[i] + b[i] - 128; });
            case Mode::interpolate:
                return apply<Size>(result, half.shift, [a, b, c](std::size_t i) {
                    return scale_byte(std::uint32_t{a[i]} * c[i] + std::uint32_t{b[i]} * (255U - c[i]));
                });
            case Mode::subtract: return apply<Size>(result, half.shift, [a, b](std::size_t i) { return a[i] - b[i]; });
            case Mode::multiply_add:
                return apply<Size>(result, half.shift, [a, b, c](std::size_t i) {
                    return std::min(scale_byte(std::uint32_t{a[i]} * b[i]) + c[i], 255U);
                });
            case Mode::add_multiply:
                return apply<Size>(result, half.shift, [a, b, c](std::size_t i) {
                    return scale_byte(std::min(std::uint32_t{a[i]} + b[i], 255U) * c[i]);
                });
            case Mode::dot3_rgb:
            case Mode::dot3_rgba:
                // Produit scalaire de deux vecteurs rangés de -1 à 1 dans des couleurs.
                return apply<Size>(result, half.shift, [a, b](std::size_t i) {
                    std::int32_t sum = 0;
                    for (std::size_t place = i % batch_size; place < Size; place += batch_size)
                        sum += (2 * a[place] - 255) * (2 * b[place] - 255);
                    return sum / 255;
                });
            }
        };
        if (!stage.passes) {
            ColorBatch after;
            calculate.template operator()<rgb_size>(stage.rgb, after.values.data());
            if (stage.rgb.mode == Mode::dot3_rgba) std::memcpy(after.channel(3), after.channel(0), batch_size);
            else calculate.template operator()<batch_size>(stage.alpha, after.channel(3));
            before = after;
        }
        reserve = next_reserve;
        if (stage.keeps_rgb) std::memcpy(next_reserve.values.data(), before.values.data(), rgb_size);
        if (stage.keeps_alpha) std::memcpy(next_reserve.channel(3), before.channel(3), batch_size);
    }
    output = before;
}

} // namespace ravenemu::n3ds
