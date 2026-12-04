#include "ppu/geometry/lighting.hpp"

#include <algorithm>

namespace ravenemu::nds::geometry {

namespace {

constexpr std::int32_t sign_extend(std::uint32_t value, unsigned bits) noexcept {
    const auto shift = 32U - bits;
    return static_cast<std::int32_t>(value << shift) >> shift;
}

std::array<std::int32_t, 3> unpack_color(std::uint32_t value) noexcept {
    return {static_cast<std::int32_t>(value & 31U), static_cast<std::int32_t>((value >> 5U) & 31U),
            static_cast<std::int32_t>((value >> 10U) & 31U)};
}

std::int64_t dot(const std::array<std::int32_t, 3>& a, const std::array<std::int32_t, 3>& b) noexcept {
    return (std::int64_t{a[0]} * b[0] + std::int64_t{a[1]} * b[1] + std::int64_t{a[2]} * b[2]) >> 12;
}

} // namespace

std::array<std::int32_t, 3> unpack_vector(std::uint32_t parameter) noexcept {
    return {sign_extend(parameter, 10) * 8, sign_extend(parameter >> 10U, 10) * 8, sign_extend(parameter >> 20U, 10) * 8};
}

std::array<std::int32_t, 3> rotate(const std::array<std::int32_t, 3>& vector, const Matrix& m) noexcept {
    std::array<std::int32_t, 3> result{};
    for (unsigned column = 0; column < 3; ++column) {
        const auto sum = std::int64_t{vector[0]} * m[column] + std::int64_t{vector[1]} * m[4 + column] + std::int64_t{vector[2]} * m[8 + column];
        result[column] = static_cast<std::int32_t>(sum >> 12);
    }
    return result;
}

void Lighting::set_material0(std::uint32_t parameter) noexcept {
    diffuse_ = unpack_color(parameter);
    ambient_ = unpack_color(parameter >> 16U);
}

void Lighting::set_material1(std::uint32_t parameter) noexcept {
    specular_ = unpack_color(parameter);
    table_ = (parameter & 0x8000U) != 0;
    emission_ = unpack_color(parameter >> 16U);
}

void Lighting::set_light_vector(std::uint32_t parameter, const Matrix& directions) noexcept {
    const auto index = parameter >> 30U;
    lights_[index] = rotate(unpack_vector(parameter), directions);
    // H = (L + (0, 0, -1,0)) / 2 : la ligne de visée ne tourne jamais.
    halves_[index] = {lights_[index][0] / 2, lights_[index][1] / 2, (lights_[index][2] - one) / 2};
}

void Lighting::set_light_color(std::uint32_t parameter) noexcept { light_colors_[parameter >> 30U] = unpack_color(parameter); }

void Lighting::set_shininess(unsigned index, std::uint32_t word) noexcept {
    for (unsigned byte = 0; byte < 4; ++byte) shininess_[index * 4 + byte] = static_cast<std::uint8_t>(word >> (8U * byte));
}

std::uint32_t Lighting::normal(std::uint32_t parameter, const Matrix& directions, unsigned enabled_lights) const noexcept {
    const auto normal = rotate(unpack_vector(parameter), directions);
    // Somme en unités de couleur (0 à 31) avec 12 bits de fraction.
    std::array<std::int64_t, 3> sum{};
    for (unsigned component = 0; component < 3; ++component) sum[component] = std::int64_t{emission_[component]} << 12;
    for (unsigned light = 0; light < 4; ++light) {
        if ((enabled_lights & (1U << light)) == 0) continue;
        const auto diffuse = std::max<std::int64_t>(0, -dot(lights_[light], normal));
        const auto facing = std::max<std::int64_t>(0, -dot(halves_[light], normal));
        auto shine = std::min<std::int64_t>((facing * facing) >> 12, one);
        const auto entry = static_cast<std::size_t>(std::min<std::int64_t>(shine >> 5, 127));
        shine = table_ ? std::int64_t{shininess_[entry]} << 4 : static_cast<std::int64_t>(entry) << 5;
        for (unsigned component = 0; component < 3; ++component) {
            const auto light_color = std::int64_t{light_colors_[light][component]};
            sum[component] += specular_[component] * light_color * shine / 31;
            sum[component] += diffuse_[component] * light_color * diffuse / 31;
            sum[component] += (ambient_[component] * light_color << 12) / 31;
        }
    }
    std::uint32_t color = 0;
    for (unsigned component = 0; component < 3; ++component) {
        const auto value = std::min<std::int64_t>((sum[component] + 2048) >> 12, 31);
        color |= static_cast<std::uint32_t>(value) << (5U * component);
    }
    return color;
}

} // namespace ravenemu::nds::geometry
