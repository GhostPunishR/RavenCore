#include "ppu/raster/texture_unit.hpp"

#include "ppu/raster/shadow_map.hpp"
#include "ppu/tiling.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

// Mélange de deux couleurs, `part` allant de 0 à 256.
[[nodiscard]] Color mixed(Color a, Color b, std::uint32_t part) noexcept {
    const auto channel = [part](std::uint8_t first, std::uint8_t second) {
        return static_cast<std::uint8_t>((first * (256U - part) + second * part + 128U) >> 8U);
    };
    return {channel(a.red, b.red), channel(a.green, b.green), channel(a.blue, b.blue), channel(a.alpha, b.alpha)};
}

// Place dans la texture, avec huit bits de fraction. Un nombre démesuré ou invalide
// n'a plus de sens : il revient au bord.
[[nodiscard]] std::int32_t fixed_position(float position, std::uint32_t size) noexcept {
    const auto scaled = position * static_cast<float>(size) * 256.0F;
    return std::fabs(scaled) < 1.0e9F ? static_cast<std::int32_t>(std::floor(scaled)) : 0;
}

} // namespace

void TextureUnit::configure(const GpuRegisters& registers, std::uint32_t number) noexcept {
    const auto config = registers[reg::texture_config];
    const auto* unit = &registers[reg::texture_unit(number)];
    border_ = color_of(unit[0]);
    height_ = unit[1] & 0x7ffU;
    width_ = unit[1] >> 16U & 0x7ffU;
    const auto parameters = unit[2];
    magnified_ = (parameters >> 1U & 1U) != 0;
    minified_ = (parameters >> 2U & 1U) != 0;
    wrap_t_ = static_cast<Wrap>(parameters >> 8U & 3U);
    wrap_s_ = static_cast<Wrap>(parameters >> 12U & 3U);
    between_levels_ = (parameters >> 24U & 1U) != 0;
    type_ = number == 0 ? static_cast<Type>(std::min(parameters >> 28U & 7U, 5U)) : Type::flat;
    // Décalage signé de 13 bits, dont huit de fraction.
    bias_ = static_cast<float>(static_cast<std::int32_t>(unit[3] << 19U) >> 19) / 256.0F;
    last_level_ = unit[3] >> 16U & 15U;
    first_level_ = unit[3] >> 24U & 15U;
    addresses_[0] = (unit[4] & 0x0fff'ffffU) << 3U;
    if (number == 0)
        for (std::uint32_t face = 1; face < addresses_.size(); ++face)
            addresses_[face] = ((unit[4] & 0x0fc0'0000U) | (unit[4U + face] & 0x003f'ffffU)) << 3U;
    format_ = static_cast<TextureFormat>(registers[reg::texture_type(number)] & 15U);
    const bool shares_coordinates = number == 2 && (config >> 13U & 1U) != 0;
    coordinates_ = number == 0 ? semantic::texture_0 : number == 1 || shares_coordinates ? semantic::texture_1 : semantic::texture_2;
    const auto shadow = registers[reg::texture_shadow];
    shadow_divides_ = (shadow & 1U) == 0;
    shadow_bias_ = static_cast<float>(shadow & 0xff'fffeU) / static_cast<float>(1U << 24U);
    enabled_ = (config >> number & 1U) != 0 && width_ != 0 && height_ != 0 && type_ != Type::off;
}

TextureUnit::Image TextureUnit::level(std::uint32_t base, std::uint32_t number) const noexcept {
    Image image{base, width_, height_};
    // Chaque niveau suit le précédent, deux fois plus petit dans chaque sens.
    for (; number != 0 && image.width > 8 && image.height > 8; --number) {
        image.address += image.width * image.height / 64U * tile_bytes(format_);
        image.width /= 2U;
        image.height /= 2U;
    }
    return image;
}

void TextureUnit::list_uses(MemoryUses& uses) const {
    const auto smallest = level(0, std::max(first_level_, last_level_));
    // Les niveaux se suivent ; un pavé incomplet compte en entier.
    const auto size = smallest.address + ((smallest.width + 7U) / 8U) * ((smallest.height + 7U) / 8U) * tile_bytes(format_);
    const std::size_t faces = type_ == Type::cube || type_ == Type::shadow_cube ? addresses_.size() : 1U;
    for (std::size_t face = 0; face < faces; ++face) uses.add({addresses_[face], std::uint64_t{addresses_[face]} + size});
}

std::int32_t TextureUnit::wrapped(std::int32_t position, std::uint32_t size, Wrap wrap) noexcept {
    const auto whole = static_cast<std::int32_t>(size);
    const auto modulo = [position](std::int32_t period) {
        const auto rest = position % period;
        return rest < 0 ? rest + period : rest;
    };
    switch (wrap) {
    case Wrap::edge: return std::clamp(position, 0, whole - 1);
    case Wrap::border: return position >= 0 && position < whole ? position : -1;
    case Wrap::repeat: return std::has_single_bit(size) ? position & (whole - 1) : modulo(whole);
    default: {
        const auto place = modulo(2 * whole);
        return place < whole ? place : 2 * whole - 1 - place;
    }
    }
}

Color TextureUnit::texel(TextureCache& cache, const Image& image, std::int32_t s, std::int32_t t) const {
    s = wrapped(s, image.width, wrap_s_);
    t = wrapped(t, image.height, wrap_t_);
    if (s < 0 || t < 0) return border_;
    // La première ligne en mémoire est celle du haut.
    const auto x = static_cast<std::uint32_t>(s);
    const auto y = image.height - 1U - static_cast<std::uint32_t>(t);
    const auto tile = (y / 8U) * (image.width / 8U) + x / 8U;
    return cache.texel(image.address + tile * tile_bytes(format_), format_, (y % 8U) * 8U + x % 8U);
}

template <class Texel>
Color TextureUnit::filtered(const Image& image, float u, float v, bool linear, Texel&& texel) {
    auto s = fixed_position(u, image.width);
    auto t = fixed_position(v, image.height);
    if (!linear) return texel(s >> 8, t >> 8);
    s -= 128;
    t -= 128;
    const auto part_s = static_cast<std::uint32_t>(s & 255);
    const auto part_t = static_cast<std::uint32_t>(t & 255);
    s >>= 8;
    t >>= 8;
    return mixed(mixed(texel(s, t), texel(s + 1, t), part_s), mixed(texel(s, t + 1), texel(s + 1, t + 1), part_s), part_t);
}

Color TextureUnit::read(TextureCache& cache, std::uint32_t base, std::uint32_t number, float u, float v, bool linear) const {
    const auto image = level(base, number);
    return filtered(image, u, v, linear, [&](std::int32_t s, std::int32_t t) { return texel(cache, image, s, t); });
}

std::uint32_t TextureUnit::cube_face(float& u, float& v, float w) const noexcept {
    const auto x = u, y = v, z = w;
    const auto width = std::fabs(x), height = std::fabs(y), depth = std::fabs(z);
    std::uint32_t face = 0;
    float across = 0.0F, up = 0.0F, axis = 0.0F;
    if (width >= height && width >= depth) {
        face = x >= 0.0F ? 0 : 1;
        across = x >= 0.0F ? -z : z;
        up = y;
        axis = width;
    } else if (height >= depth) {
        face = y >= 0.0F ? 2 : 3;
        across = x;
        up = y >= 0.0F ? -z : z;
        axis = height;
    } else {
        face = z >= 0.0F ? 4 : 5;
        across = z >= 0.0F ? x : -x;
        up = y;
        axis = depth;
    }
    u = (across / axis + 1.0F) * 0.5F;
    v = (up / axis + 1.0F) * 0.5F;
    return face;
}

void TextureUnit::sample(TextureCache& cache, const FragmentBatch& batch, const PerFragment<float>& footprint, FragmentMask mask,
                         ColorBatch& output) const {
    if (reads_shadows()) return sample_shadows(cache, batch, mask, output);
    const auto& us = batch.values[coordinates_];
    const auto& vs = batch.values[coordinates_ + 1U];
    const auto& ws = batch.values[semantic::texture_0_depth];
    const bool detailed = needs_footprint();
    for (; mask != 0; mask &= mask - 1U) {
        const auto index = static_cast<std::size_t>(std::countr_zero(mask));
        auto u = us[index], v = vs[index];
        auto base = addresses_[0];
        if (type_ == Type::cube) base = addresses_[cube_face(u, v, ws[index])];
        else if (type_ == Type::projection) {
            u /= ws[index];
            v /= ws[index];
        }
        if (!detailed) {
            output.set(index, read(cache, base, first_level_ < last_level_ ? first_level_ : 0U, u, v, magnified_));
            continue;
        }
        const auto detail = std::log2(footprint[index]) + bias_;
        const auto bounded = std::clamp(detail == detail ? detail : 0.0F, static_cast<float>(first_level_),
                                        static_cast<float>(std::max(first_level_, last_level_)));
        const bool linear = detail > 0.0F ? minified_ : magnified_;
        if (!between_levels_) {
            output.set(index, read(cache, base, static_cast<std::uint32_t>(bounded + 0.5F), u, v, linear));
            continue;
        }
        const auto number = static_cast<std::uint32_t>(bounded);
        const auto part = static_cast<std::uint32_t>((bounded - static_cast<float>(number)) * 256.0F);
        const auto near = read(cache, base, number, u, v, linear);
        output.set(index, part == 0 ? near : mixed(near, read(cache, base, number + 1U, u, v, linear), part));
    }
}

// La troisième coordonnée est la profondeur du pixel vue de la lumière ; pour un cube,
// c'est la plus grande des trois. Chaque voisin est comparé avant le mélange.
void TextureUnit::sample_shadows(TextureCache& cache, const FragmentBatch& batch, FragmentMask mask, ColorBatch& output) const {
    for (; mask != 0; mask &= mask - 1U) {
        const auto index = static_cast<std::size_t>(std::countr_zero(mask));
        auto u = batch.values[coordinates_][index], v = batch.values[coordinates_ + 1U][index];
        const auto w = batch.values[semantic::texture_0_depth][index];
        auto image = Image{addresses_[0], width_, height_};
        auto depth = w;
        if (type_ == Type::shadow_cube) {
            depth = std::max({std::fabs(u), std::fabs(v), std::fabs(w)});
            image.address = addresses_[cube_face(u, v, w)];
        } else if (shadow_divides_) {
            u /= w;
            v /= w;
        }
        const auto place = ShadowTexel::depth_of(depth - shadow_bias_);
        output.set(index, filtered(image, u, v, magnified_, [&](std::int32_t s, std::int32_t t) {
            const auto light = ShadowTexel::of(texel(cache, image, s, t)).light_at(place);
            return Color{light, light, light, light};
        }));
    }
}

} // namespace ravenemu::n3ds
