#include "ppu/raster/fragment_lighting.hpp"

#include "ppu/small_float.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::uint32_t spot_tables = 8, distance_tables = 16;

template <class Function>
void each(Function&& function) noexcept {
    for (std::size_t index = 0; index < batch_size; ++index) function(index);
}

// Couleur d'un registre d'éclairage : bleu, vert, rouge, tous les dix bits.
[[nodiscard]] std::array<float, 3> light_color(std::uint32_t value) noexcept {
    const auto channel = [value](unsigned shift) { return static_cast<float>(value >> shift & 0xffU) / 255.0F; };
    return {channel(20), channel(10), channel(0)};
}
// Nombre signé de 13 bits, dont onze de fraction.
[[nodiscard]] float fixed_direction(std::uint32_t value) noexcept {
    return static_cast<float>(static_cast<std::int32_t>(value << 19U) >> 19) / 2048.0F;
}

// Facteurs dont la configuration choisie dispose ; les autres valent un.
[[nodiscard]] std::uint32_t available_factors(std::uint32_t configuration) noexcept {
    constexpr auto factors = [](auto... numbers) { return ((1U << numbers) | ...); };
    constexpr std::array<std::uint32_t, 7> table{factors(0, 6, 2), factors(3, 6, 2), factors(0, 1, 6), factors(0, 1, 3),
                                                 0x7fU & ~factors(3), 0x7fU & ~factors(1), 0x7fU & ~factors(4, 5)};
    return configuration < table.size() ? table[configuration] : 0x7fU;
}

template <class Directions>
void normalize(Directions& vector) noexcept {
    each([&](std::size_t i) {
        const auto square = vector.x[i] * vector.x[i] + vector.y[i] * vector.y[i] + vector.z[i] * vector.z[i];
        const auto inverse = 1.0F / std::sqrt(std::max(square, 1.0e-30F));
        vector.x[i] *= inverse;
        vector.y[i] *= inverse;
        vector.z[i] *= inverse;
    });
}
template <class Directions>
void dot(const Directions& a, const Directions& b, PerFragment<float>& output) noexcept {
    each([&](std::size_t i) { output[i] = a.x[i] * b.x[i] + a.y[i] * b.y[i] + a.z[i] * b.z[i]; });
}

void multiply(PerFragment<float>& values, const PerFragment<float>& factors) noexcept {
    each([&](std::size_t i) { values[i] *= factors[i]; });
}
void add(PerFragment<float>& values, const PerFragment<float>& others) noexcept {
    each([&](std::size_t i) { values[i] += others[i]; });
}
void store(const PerFragment<float>& values, std::uint8_t* output) noexcept {
    each([&](std::size_t i) { output[i] = static_cast<std::uint8_t>(static_cast<std::int32_t>(std::min(std::max(values[i], 0.0F), 1.0F) * 255.0F + 0.5F)); });
}

} // namespace

// --- Tables et réglages ---

void FragmentLighting::write_table(std::uint32_t position, std::uint32_t value) {
    const auto table = position >> 8U & 31U;
    if (table >= tables_->size()) return;
    // Écart avec l'entrée suivante : onze bits de fraction et un signe.
    const auto size = static_cast<float>(value >> 12U & 0x7ffU) / 2048.0F;
    tables_.edit()[table][position & 0xffU] = {static_cast<float>(value & 0xfffU) / 4096.0F, (value >> 23U & 1U) != 0 ? -size : size};
}

void FragmentLighting::configure(const GpuRegisters& registers) noexcept {
    enabled_ = (registers[reg::lighting_enable] & 1U) != 0 && (registers[reg::lighting_disable] & 1U) == 0;
    bump_unit_ = shadow_unit_ = texture_count;
    if (!enabled_) return;
    const auto config = registers[reg::lighting_config];
    const auto off = registers[reg::lighting_off];
    const auto bit = [](std::uint32_t value, unsigned number) { return (value >> number & 1U) != 0; };

    const auto available = available_factors(config >> 4U & 15U);
    for (unsigned number = 0; number < factor_count; ++number) {
        constexpr std::array<float, 8> scales{1.0F, 2.0F, 4.0F, 8.0F, 1.0F, 1.0F, 0.25F, 0.5F};
        const auto field = [&](std::uint32_t name) { return registers[name] >> (4U * number) & 7U; };
        // Le projecteur se coupe lumière par lumière.
        const bool used = (available >> number & 1U) != 0 && (number == spot || !bit(off, 16U + number));
        readings_[number] = {used, (field(reg::lighting_signed) & 2U) == 0,
                             static_cast<Angle>(std::min(field(reg::lighting_input), 5U)), scales[field(reg::lighting_scale)]};
    }

    light_count_ = (registers[reg::light_count] & 7U) + 1U;
    for (std::size_t place = 0; place < light_count_; ++place) {
        const auto number = static_cast<std::uint8_t>(registers[reg::light_order] >> (4U * place) & 7U);
        const auto* light = &registers[reg::light(number)];
        const auto options = light[9];
        lights_[place] = {.number = number,
                          .specular_0 = light_color(light[0]),
                          .specular_1 = light_color(light[1]),
                          .diffuse = light_color(light[2]),
                          .ambient = light_color(light[3]),
                          .position = {float16(light[4] & 0xffffU), float16(light[4] >> 16U), float16(light[5] & 0xffffU)},
                          .spot = {fixed_direction(light[6]), fixed_direction(light[6] >> 16U), fixed_direction(light[7])},
                          .directional = bit(options, 0),
                          .two_sided = bit(options, 1),
                          .geometric_0 = bit(options, 2),
                          .geometric_1 = bit(options, 3),
                          .spotted = readings_[spot].used && !bit(off, 8U + number),
                          .attenuated = !bit(off, 24U + number),
                          .shadowed = bit(config, 0) && !bit(off, number),
                          .distance_bias = float20(light[10] & 0xf'ffffU),
                          .distance_scale = float20(light[11] & 0xf'ffffU)};
    }
    ambient_ = light_color(registers[reg::lighting_ambient]);

    const auto unit = [&](unsigned shift) { return std::min<std::size_t>(config >> shift & 3U, texture_count); };
    const auto bump = config >> 28U & 3U;
    if (bump == 1 || bump == 2) bump_unit_ = unit(22);
    if (bit(config, 0)) shadow_unit_ = unit(24);
    bump_is_tangent_ = bump == 2;
    bump_keeps_z_ = bit(config, 30);
    clamps_highlights_ = bit(config, 27);
    fresnel_primary_ = bit(config, 2) && readings_[fresnel].used;
    fresnel_secondary_ = bit(config, 3) && readings_[fresnel].used;
    shadows_primary_ = bit(config, 16);
    shadows_secondary_ = bit(config, 17);
    inverts_shadow_ = bit(config, 18);
    shadows_alpha_ = bit(config, 19);

    const auto lights = std::span{lights_}.first(light_count_);
    const auto sees = [&](Factor factor) {
        const auto angle = readings_[factor].angle;
        return readings_[factor].used && angle != Angle::light_normal && angle != Angle::spot_light;
    };
    uses_view_ = std::ranges::any_of(lights, [&](const Light& light) {
        return !light.directional || light.geometric_0 || light.geometric_1 || (light.spotted && sees(spot));
    }) || std::ranges::any_of(std::array{distribution_0, distribution_1, fresnel, blue, green, red}, sees);
}

// --- Lecture des tables ---

void FragmentLighting::read(const Table& table, const Lane& input, Lane& output) const noexcept {
    each([&](std::size_t i) {
        // Écrit ainsi, un NaN vaut zéro.
        const auto place = std::min(std::max(0.0F, input[i] * 256.0F), 255.9999F);
        const auto number = static_cast<std::int32_t>(place);
        const auto& entry = table[static_cast<std::size_t>(number)];
        output[i] = entry.value + entry.difference * (place - static_cast<float>(number));
    });
}

void FragmentLighting::read(const Table& table, const Reading& reading, const Lane& input, Lane& output) const noexcept {
    if (reading.absolute) {
        Lane size;
        each([&](std::size_t i) { size[i] = std::fabs(input[i]); });
        read(table, size, output);
    } else {
        // Entrées 0 à 127 pour les angles positifs, 128 à 255 de -1 à 0.
        each([&](std::size_t i) {
            const auto place = std::min(std::max(0.0F, input[i] * 128.0F + 128.0F), 255.9999F);
            const auto number = static_cast<std::int32_t>(place);
            const auto& entry = table[static_cast<std::size_t>(number ^ 128)];
            output[i] = entry.value + entry.difference * (place - static_cast<float>(number));
        });
    }
    if (reading.scale != 1.0F) each([&](std::size_t i) { output[i] *= reading.scale; });
}

// --- Calcul d'un lot ---

// Vecteurs du lot dans le repère de l'œil, calculés à la demande. Le quaternion du sommet
// y mène depuis le repère de la surface, où la normale est z et la tangente x.
class FragmentLighting::Surface {
public:
    Surface(const FragmentLighting& lighting, const FragmentBatch& batch, std::span<const ColorBatch, texture_count> textures) noexcept
        : lighting_(lighting), batch_(batch), textures_(textures),
          axis_{batch.values[semantic::normal_frame], batch.values[semantic::normal_frame + 1U], batch.values[semantic::normal_frame + 2U]},
          real_(batch.values[semantic::normal_frame + 3U]) {
        each([&](std::size_t i) {
            const auto square = axis_.x[i] * axis_.x[i] + axis_.y[i] * axis_.y[i] + axis_.z[i] * axis_.z[i] + real_[i] * real_[i];
            const auto inverse = 1.0F / std::sqrt(std::max(square, 1.0e-30F));
            axis_.x[i] *= inverse;
            axis_.y[i] *= inverse;
            axis_.z[i] *= inverse;
            real_[i] *= inverse;
        });
        orient(2, !lighting.bump_is_tangent_, normal_);
    }

    [[nodiscard]] const Directions& normal() const noexcept { return normal_; }
    [[nodiscard]] const Directions& tangent() noexcept {
        if (!std::exchange(tangent_known_, true)) orient(0, lighting_.bump_is_tangent_, tangent_);
        return tangent_;
    }
    [[nodiscard]] const Directions& view() noexcept {
        if (std::exchange(view_known_, true)) return view_;
        view_ = {batch_.values[semantic::view], batch_.values[semantic::view + 1U], batch_.values[semantic::view + 2U]};
        normalize(view_);
        return view_;
    }

private:
    // L'axe `number` de la surface, ou le relief que donne la texture à sa place.
    void orient(unsigned number, bool bumped, Directions& vector) const noexcept {
        if (bumped && lighting_.bump_unit_ < texture_count) {
            // La texture donne le vecteur, de -1 à 1 dans chaque couleur.
            const auto& texture = textures_[lighting_.bump_unit_];
            const auto component = [](std::uint8_t value) { return static_cast<float>(value) * (2.0F / 255.0F) - 1.0F; };
            each([&](std::size_t i) {
                vector.x[i] = component(texture.channel(0)[i]);
                vector.y[i] = component(texture.channel(1)[i]);
                vector.z[i] = lighting_.bump_keeps_z_ ? component(texture.channel(2)[i])
                                                      : std::sqrt(std::max(0.0F, 1.0F - vector.x[i] * vector.x[i] - vector.y[i] * vector.y[i]));
            });
        } else {
            vector.x.fill(number == 0 ? 1.0F : 0.0F);
            vector.y.fill(0.0F);
            vector.z.fill(number == 2 ? 1.0F : 0.0F);
        }
        each([&](std::size_t i) {
            const auto a = axis_.x[i], b = axis_.y[i], c = axis_.z[i], w = real_[i];
            const auto x = b * vector.z[i] - c * vector.y[i] + w * vector.x[i];
            const auto y = c * vector.x[i] - a * vector.z[i] + w * vector.y[i];
            const auto z = a * vector.y[i] - b * vector.x[i] + w * vector.z[i];
            vector.x[i] += 2.0F * (b * z - c * y);
            vector.y[i] += 2.0F * (c * x - a * z);
            vector.z[i] += 2.0F * (a * y - b * x);
        });
    }

    const FragmentLighting& lighting_;
    const FragmentBatch& batch_;
    std::span<const ColorBatch, texture_count> textures_;
    Directions axis_;
    Lane real_;
    Directions normal_, tangent_, view_;
    bool tangent_known_{}, view_known_{};
};

// Une lumière sur les pixels du lot : distance et angles ne sont calculés qu'à la demande.
class FragmentLighting::Incidence {
public:
    Incidence(Surface& surface, const Light& light, const FragmentBatch& batch) noexcept : surface_(surface), light_(light) {
        // Le vecteur de vue va du pixel à l'œil, à l'origine : il est l'opposé de sa position.
        const auto toward = [&](std::size_t axis, Lane& output) {
            output.fill(light.position[axis]);
            if (!light.directional) add(output, batch.values[semantic::view + axis]);
        };
        toward(0, light_direction_.x);
        toward(1, light_direction_.y);
        toward(2, light_direction_.z);
        if (light.attenuated) {
            dot(light_direction_, light_direction_, distance_);
            each([&](std::size_t i) { distance_[i] = std::sqrt(distance_[i]); });
        }
        normalize(light_direction_);
        auto& facing = angles_[static_cast<std::size_t>(Angle::light_normal)];
        dot(surface.normal(), light_direction_, facing);
        known_ = 1U << static_cast<unsigned>(Angle::light_normal);
        if (light.two_sided) each([&](std::size_t i) { diffuse_[i] = std::fabs(facing[i]); });
        else each([&](std::size_t i) { diffuse_[i] = std::max(facing[i], 0.0F); });
    }

    // Seulement pour une lumière qui faiblit avec elle.
    [[nodiscard]] const Lane& distance() const noexcept { return distance_; }
    [[nodiscard]] const Lane& diffuse() const noexcept { return diffuse_; }
    void geometric(Lane& output) noexcept {
        static_cast<void>(half());
        each([&](std::size_t i) { output[i] = std::min(diffuse_[i] / std::max(half_square_[i], 1.0e-6F), 1.0F); });
    }
    [[nodiscard]] const Lane& cosine(Angle angle) noexcept {
        const auto number = static_cast<unsigned>(angle);
        auto& output = angles_[number];
        if ((known_ >> number & 1U) != 0) return output;
        known_ |= 1U << number;
        switch (angle) {
        case Angle::normal_half: dot(surface_.normal(), half(), output); break;
        case Angle::view_half: dot(surface_.view(), half(), output); break;
        case Angle::normal_view: dot(surface_.normal(), surface_.view(), output); break;
        case Angle::spot_light:
            each([&](std::size_t i) {
                output[i] = light_direction_.x[i] * light_.spot[0] + light_direction_.y[i] * light_.spot[1] + light_direction_.z[i] * light_.spot[2];
            });
            break;
        case Angle::tangent_half: {
            // Le demi-vecteur, ramené dans le plan de la surface.
            const auto& across = cosine(Angle::normal_half);
            const auto& normal = surface_.normal();
            Directions flat;
            each([&](std::size_t i) {
                flat.x[i] = half_.x[i] - normal.x[i] * across[i];
                flat.y[i] = half_.y[i] - normal.y[i] * across[i];
                flat.z[i] = half_.z[i] - normal.z[i] * across[i];
            });
            normalize(flat);
            dot(surface_.tangent(), flat, output);
            break;
        }
        default: break;
        }
        return output;
    }

private:
    // Direction à mi-chemin entre la lumière et l'œil.
    [[nodiscard]] const Directions& half() noexcept {
        if (std::exchange(half_known_, true)) return half_;
        const auto& view = surface_.view();
        each([&](std::size_t i) {
            half_.x[i] = light_direction_.x[i] + view.x[i];
            half_.y[i] = light_direction_.y[i] + view.y[i];
            half_.z[i] = light_direction_.z[i] + view.z[i];
        });
        dot(half_, half_, half_square_);
        normalize(half_);
        return half_;
    }

    Surface& surface_;
    const Light& light_;
    Directions light_direction_, half_;
    Lane distance_, diffuse_, half_square_;
    std::array<Lane, static_cast<std::size_t>(Angle::count)> angles_;
    std::uint32_t known_{};
    bool half_known_{};
};

void FragmentLighting::read(Factor factor, std::size_t table, Incidence& incidence, Lane& output) const noexcept {
    const auto& reading = readings_[factor];
    read((*tables_)[table], reading, incidence.cosine(reading.angle), output);
}

FragmentLighting::Lane FragmentLighting::strength(const Light& light, Incidence& incidence) const noexcept {
    Lane result, value;
    result.fill(1.0F);
    if (light.spotted) {
        read(spot, spot_tables + light.number, incidence, value);
        multiply(result, value);
    }
    if (light.attenuated) {
        each([&](std::size_t i) { value[i] = light.distance_bias + light.distance_scale * incidence.distance()[i]; });
        Lane faded;
        read((*tables_)[distance_tables + light.number], value, faded);
        multiply(result, faded);
    }
    return result;
}

// Reflets : deux termes, chacun avec sa répartition.
void FragmentLighting::add_reflections(const Light& light, Incidence& incidence, const Lane& strength, const Sum* shadow, Sum& sum) const noexcept {
    Lane first = strength, second = strength, value;
    const auto shape = [&](Lane& term, Factor distribution, bool geometric) {
        if (readings_[distribution].used) {
            read(distribution, distribution, incidence, value);
            multiply(term, value);
        }
        if (!geometric) return;
        incidence.geometric(value);
        multiply(term, value);
    };
    shape(first, distribution_0, light.geometric_0);
    shape(second, distribution_1, light.geometric_1);
    if (clamps_highlights_)
        each([&](std::size_t i) {
            const auto lit = incidence.diffuse()[i] > 0.0F ? 1.0F : 0.0F;
            first[i] *= lit;
            second[i] *= lit;
        });
    for (std::size_t channel = 0; channel < 3; ++channel) {
        // Sans table pour le vert ou le bleu, celle du rouge sert aux trois.
        const auto own = static_cast<Factor>(red - channel);
        const auto reflection = readings_[own].used ? own : red;
        if (readings_[reflection].used) read(reflection, reflection, incidence, value);
        else value.fill(1.0F);
        Lane sharp;
        each([&](std::size_t i) { sharp[i] = light.specular_0[channel] * first[i] + light.specular_1[channel] * second[i] * value[i]; });
        if (shadow != nullptr) multiply(sharp, (*shadow)[channel]);
        add(sum[channel], sharp);
    }
}

void FragmentLighting::shade(const FragmentBatch& batch, std::span<const ColorBatch, texture_count> textures, ColorBatch* primary,
                             ColorBatch* secondary) const noexcept {
    Surface surface{*this, batch, textures};
    Sum diffuse_sum, specular_sum, shadow;
    for (std::size_t channel = 0; channel < 3; ++channel) {
        diffuse_sum[channel].fill(ambient_[channel]);
        specular_sum[channel].fill(0.0F);
    }
    diffuse_sum[3].fill(1.0F);
    specular_sum[3].fill(1.0F);
    if (shadow_unit_ < texture_count)
        for (std::size_t channel = 0; channel < 4; ++channel)
            each([&](std::size_t i) {
                const auto value = static_cast<float>(textures[shadow_unit_].channel(channel)[i]) / 255.0F;
                shadow[channel][i] = inverts_shadow_ ? 1.0F - value : value;
            });

    for (std::size_t place = 0; place < light_count_; ++place) {
        const auto& light = lights_[place];
        Incidence incidence{surface, light, batch};
        const auto strength = this->strength(light, incidence);
        const bool shadowed = light.shadowed && shadow_unit_ < texture_count;
        if (primary != nullptr)
            for (std::size_t channel = 0; channel < 3; ++channel) {
                Lane soft;
                each([&](std::size_t i) { soft[i] = strength[i] * (light.ambient[channel] + light.diffuse[channel] * incidence.diffuse()[i]); });
                if (shadowed && shadows_primary_) multiply(soft, shadow[channel]);
                add(diffuse_sum[channel], soft);
            }
        if (secondary != nullptr) add_reflections(light, incidence, strength, shadowed && shadows_secondary_ ? &shadow : nullptr, specular_sum);
        // L'alpha ne se cumule pas : celui de la dernière lumière reste.
        if (place + 1U != light_count_) continue;
        if (fresnel_primary_ || fresnel_secondary_) {
            Lane value;
            read(fresnel, fresnel, incidence, value);
            if (fresnel_primary_) diffuse_sum[3] = value;
            if (fresnel_secondary_) specular_sum[3] = value;
        }
        if (shadowed && shadows_alpha_) {
            multiply(diffuse_sum[3], shadow[3]);
            multiply(specular_sum[3], shadow[3]);
        }
    }
    for (std::size_t channel = 0; channel < 4; ++channel) {
        if (primary != nullptr) store(diffuse_sum[channel], primary->channel(channel));
        if (secondary != nullptr) store(specular_sum[channel], secondary->channel(channel));
    }
}

} // namespace ravenemu::n3ds
