#include "ppu/raster/procedural_texture.hpp"

#include "ppu/small_float.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

// Au-delà, une coordonnée n'a plus de partie fractionnaire ; un NaN revient à zéro.
[[nodiscard]] float bounded(float value) noexcept {
    constexpr float limit = 1.0e6F;
    return std::fabs(value) < limit ? value : 0.0F;
}

// Valeur de -1 à 1 propre à chaque point du quadrillage du bruit.
[[nodiscard]] float lattice(std::int32_t x, std::int32_t y) noexcept {
    auto value = static_cast<std::uint32_t>(x) * 0x9e37'79b1U + static_cast<std::uint32_t>(y) * 0xc2b2'ae35U;
    value = (value ^ value >> 15U) * 0x2c1b'3c6dU;
    return static_cast<float>((value ^ value >> 13U) >> 24U) / 127.5F - 1.0F;
}

} // namespace

// --- Tables et réglages ---

void ProceduralTexture::write_table(std::uint32_t position, std::uint32_t value) {
    auto& tables = tables_.edit();
    const auto index = position & 0xffU;
    const auto write = [&](Table& table) {
        // Valeur, puis écart signé avec l'entrée suivante, sur douze bits chacun.
        const auto difference = static_cast<std::int32_t>(value << 8U) >> 20;
        table[index % table.size()] = {static_cast<float>(value & 0xfffU) / 4095.0F, static_cast<float>(difference) / 4095.0F};
    };
    switch (position >> 8U & 15U) {
    case 0: return write(tables.noise);
    case 2: return write(tables.rgb_map);
    case 3: return write(tables.alpha_map);
    case 4:
        for (unsigned channel = 0; channel < 4; ++channel) tables.colors[index][channel] = static_cast<float>(value >> (8U * channel) & 0xffU);
        return;
    case 5:  // moitié de l'écart avec la couleur suivante
        for (unsigned channel = 0; channel < 4; ++channel)
            tables.differences[index][channel] = 2.0F * static_cast<float>(static_cast<std::int32_t>(value << (24U - 8U * channel)) >> 24);
        return;
    default: return;
    }
}

void ProceduralTexture::configure(const GpuRegisters& registers) noexcept {
    const auto config = registers[reg::texture_config];
    constexpr std::array<std::size_t, 4> places{semantic::texture_0, semantic::texture_1, semantic::texture_2, semantic::texture_2};
    coordinates_ = places[config >> 8U & 3U];
    const auto* unit = &registers[reg::procedural];
    const auto amplitude = [](std::uint32_t value) { return static_cast<float>(static_cast<std::int32_t>(value << 16U) >> 16) / 4096.0F; };
    const auto clamp = [](std::uint32_t value) { return static_cast<Clamp>(std::min(value & 7U, 4U)); };
    const auto shape = [](std::uint32_t value) { return static_cast<Shape>(std::min(value & 15U, 9U)); };
    u_ = {clamp(unit[0]), static_cast<std::uint8_t>(unit[0] >> 16U & 3U), amplitude(unit[1]), float16(unit[3] & 0xffffU), float16(unit[1] >> 16U)};
    v_ = {clamp(unit[0] >> 3U), static_cast<std::uint8_t>(unit[0] >> 18U & 3U), amplitude(unit[2]), float16(unit[3] >> 16U), float16(unit[2] >> 16U)};
    rgb_shape_ = shape(unit[0] >> 6U);
    alpha_shape_ = shape(unit[0] >> 10U);
    separate_alpha_ = (unit[0] >> 14U & 1U) != 0;
    noisy_ = (unit[0] >> 15U & 1U) != 0;
    bias_ = float16((unit[0] >> 20U & 0xffU) | (unit[4] >> 19U & 0xffU) << 8U);

    const auto filter = std::min(unit[4] & 7U, 5U);
    linear_ = (filter & 1U) != 0;
    has_levels_ = filter >= 2;
    between_levels_ = filter >= 4;
    first_level_ = static_cast<float>(std::min(unit[4] >> 3U & 15U, 7U));
    last_level_ = std::max(first_level_, static_cast<float>(std::min(unit[4] >> 7U & 15U, 7U)));
    width_ = unit[4] >> 11U & 0xffU;
    enabled_ = (config >> 10U & 1U) != 0 && width_ != 0;
    for (unsigned level = 0; level < offsets_.size(); ++level) offsets_[level] = static_cast<std::uint8_t>(unit[5U + level / 4U] >> (8U * (level % 4U)));
}

// --- Étapes du calcul ---

float ProceduralTexture::read(const Table& table, float place) noexcept {
    const auto position = std::clamp(place, 0.0F, 1.0F) * static_cast<float>(table.size());
    const auto number = std::min(static_cast<std::size_t>(position), table.size() - 1U);
    return table[number].value + table[number].difference * (position - static_cast<float>(number));
}

// Le tirage de la console n'est pas documenté : l'allure est la bonne, pas chaque détail.
float ProceduralTexture::noise(float u, float v) const noexcept {
    const auto x = bounded(u * u_.frequency + u_.phase), y = bounded(v * v_.frequency + v_.phase);
    const auto left = std::floor(x), low = std::floor(y);
    const auto column = static_cast<std::int32_t>(left), row = static_cast<std::int32_t>(low);
    const auto across = read(tables_->noise, x - left), up = read(tables_->noise, y - low);
    const auto mixed = [](float a, float b, float part) { return a + (b - a) * part; };
    return mixed(mixed(lattice(column, row), lattice(column + 1, row), across), mixed(lattice(column, row + 1), lattice(column + 1, row + 1), across), up);
}

// Une rangée sur deux se décale d'une demi-période.
float ProceduralTexture::shifted(float position, float other, const Direction& direction) noexcept {
    if (direction.shift != 1 && direction.shift != 2) return position;
    const bool odd = (static_cast<std::int32_t>(std::floor(other)) & 1) != 0;
    if (odd != (direction.shift == 1)) return position;
    return position + (direction.clamp == Clamp::mirror ? 1.0F : 0.5F);
}

float ProceduralTexture::wrapped(float position, Clamp clamp) noexcept {
    position = std::fabs(position);
    switch (clamp) {
    case Clamp::zero: return position > 1.0F ? 0.0F : position;
    case Clamp::edge: return std::min(position, 1.0F);
    case Clamp::repeat: return position - std::floor(position);
    case Clamp::mirror: {
        const auto whole = std::floor(position);
        return (static_cast<std::int32_t>(whole) & 1) != 0 ? 1.0F - (position - whole) : position - whole;
    }
    default: return position > 0.5F ? 1.0F : 0.0F;
    }
}

float ProceduralTexture::shape(Shape shape, float u, float v) noexcept {
    const auto radius = [u, v] { return std::sqrt(u * u + v * v); };
    switch (shape) {
    case Shape::u: return u;
    case Shape::u2: return u * u;
    case Shape::v: return v;
    case Shape::v2: return v * v;
    case Shape::sum: return (u + v) * 0.5F;
    case Shape::square_sum: return (u * u + v * v) * 0.5F;
    case Shape::radius: return std::min(radius(), 1.0F);
    case Shape::minimum: return std::min(u, v);
    case Shape::maximum: return std::max(u, v);
    default: return std::min((radius() + std::max(u, v)) * 0.5F, 1.0F);  // entre le rayon et le maximum
    }
}

ProceduralTexture::Channels ProceduralTexture::color(float place, std::uint32_t level) const noexcept {
    const auto last = static_cast<float>(std::max(width_ >> level, 1U) - 1U);
    const auto position = std::clamp(place, 0.0F, 1.0F) * last;
    const auto number = static_cast<std::uint32_t>(linear_ ? position : position + 0.5F);
    const auto entry = (offsets_[level] + number) & 0xffU;
    auto result = tables_->colors[entry];
    if (linear_)
        for (std::size_t channel = 0; channel < 4; ++channel) result[channel] += tables_->differences[entry][channel] * (position - static_cast<float>(number));
    return result;
}

void ProceduralTexture::sample(const FragmentBatch& batch, const PerFragment<float>& footprint, FragmentMask mask, ColorBatch& output) const noexcept {
    for (; mask != 0; mask &= mask - 1U) {
        const auto index = static_cast<std::size_t>(std::countr_zero(mask));
        // Les valeurs absolues d'abord : le motif est symétrique, bruit compris.
        auto u = std::fabs(bounded(batch.values[coordinates_][index]));
        auto v = std::fabs(bounded(batch.values[coordinates_ + 1U][index]));
        if (noisy_) {
            const auto offset = noise(u, v);
            u += u_.amplitude * offset;
            v += v_.amplitude * offset;
        }
        const auto across = wrapped(shifted(u, v, u_), u_.clamp);
        const auto up = wrapped(shifted(v, u, v_), v_.clamp);
        const auto place = read(tables_->rgb_map, shape(rgb_shape_, across, up));

        Channels color;
        if (has_levels_) {
            const auto detail = std::log2(std::max(footprint[index], 1.0e-20F)) + bias_;
            const auto level = std::min(std::max(first_level_, detail), last_level_);
            const auto number = static_cast<std::uint32_t>(between_levels_ ? level : level + 0.5F);
            color = this->color(place, number);
            const auto part = level - static_cast<float>(number);
            if (between_levels_ && part > 0.0F) {
                const auto next = this->color(place, number + 1U);
                for (std::size_t channel = 0; channel < 4; ++channel) color[channel] += (next[channel] - color[channel]) * part;
            }
        } else {
            color = this->color(place, 0);
        }
        if (separate_alpha_) color[3] = 255.0F * read(tables_->alpha_map, shape(alpha_shape_, across, up));
        const auto byte = [&color](std::size_t channel) { return static_cast<std::uint8_t>(std::clamp(color[channel], 0.0F, 255.0F) + 0.5F); };
        output.set(index, {byte(0), byte(1), byte(2), byte(3)});
    }
}

} // namespace ravenemu::n3ds
