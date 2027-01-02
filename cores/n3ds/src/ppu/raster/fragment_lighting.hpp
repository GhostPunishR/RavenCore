#pragma once

#include "ppu/gpu_registers.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/shared_table.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <span>

// Éclairage calculé à chaque pixel : jusqu'à huit lumières, dont les facteurs viennent
// de tables remplies par le programme (GBATEK, « 3DS GPU Fragment Lighting »).
namespace ravenemu::n3ds {

class FragmentLighting {
public:
    static constexpr std::size_t texture_count = 3;

    // `position` : registre de rang, table et entrée.
    void write_table(std::uint32_t position, std::uint32_t value);
    void configure(const GpuRegisters& registers) noexcept;
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    // L'éclairage lit la texture de cette unité : relief ou ombre.
    [[nodiscard]] bool uses_texture(std::size_t unit) const noexcept { return enabled_ && (bump_unit_ == unit || shadow_unit_ == unit); }
    // Un calcul dépend de la place du pixel devant l'œil.
    [[nodiscard]] bool uses_view() const noexcept { return uses_view_; }

    // `primary` reçoit la lumière diffuse et ambiante, `secondary` les reflets ; l'un des
    // deux peut manquer si rien ne le lit.
    void shade(const FragmentBatch& batch, std::span<const ColorBatch, texture_count> textures, ColorBatch* primary, ColorBatch* secondary) const noexcept;

    // Le reste se relit dans les registres.
    template <class Archive>
    void serialize(Archive& archive) { archive(tables_); }

private:
    using Lane = PerFragment<float>;
    struct Directions {
        Lane x, y, z;
    };
    struct Entry {
        static constexpr float largest = 1;  // plus que toute valeur écrite par un programme
        template <class Archive>
        void serialize(Archive& archive) {
            archive(value, difference);
            archive.require(std::abs(value) <= largest && std::abs(difference) <= largest);
        }

        float value{};
        float difference{};
    };
    using Table = std::array<Entry, 256>;

    // Facteurs lus dans des tables, sous leur numéro dans les registres.
    enum Factor : std::uint8_t { distribution_0, distribution_1, spot, fresnel, blue, green, red, factor_count };
    // Angle qui sert d'entrée à une table.
    enum class Angle : std::uint8_t { normal_half, view_half, normal_view, light_normal, spot_light, tangent_half, count };
    struct Reading {
        bool used{};
        bool absolute{};  // la table couvre 0 à 1 plutôt que -1 à 1
        Angle angle{};
        float scale{1.0F};
    };
    using Light3 = std::array<float, 3>;
    struct Light {
        std::uint8_t number{};
        Light3 specular_0{}, specular_1{}, diffuse{}, ambient{};
        Light3 position{};  // ou direction
        Light3 spot{};      // sens opposé à celui du projecteur
        bool directional{}, two_sided{}, geometric_0{}, geometric_1{};
        bool spotted{}, attenuated{}, shadowed{};
        float distance_bias{}, distance_scale{};
    };
    class Surface;    // l'orientation des pixels du lot
    class Incidence;  // une lumière sur eux
    using Sum = std::array<Lane, 4>;

    void read(Factor factor, std::size_t table, Incidence& incidence, Lane& output) const noexcept;
    // Part d'une lumière qui atteint chaque pixel : projecteur et distance.
    [[nodiscard]] Lane strength(const Light& light, Incidence& incidence) const noexcept;
    void add_reflections(const Light& light, Incidence& incidence, const Lane& strength, const Sum* shadow, Sum& sum) const noexcept;
    void read(const Table& table, const Reading& reading, const Lane& input, Lane& output) const noexcept;
    void read(const Table& table, const Lane& input, Lane& output) const noexcept;  // entrée de 0 à 1

    SharedTable<std::array<Table, 24>> tables_;
    bool enabled_{};
    std::array<Reading, factor_count> readings_{};
    std::array<Light, 8> lights_{};
    std::size_t light_count_{};
    Light3 ambient_{};
    std::size_t bump_unit_{texture_count}, shadow_unit_{texture_count};  // `texture_count` : aucune
    bool bump_is_tangent_{}, bump_keeps_z_{};
    bool uses_view_{};
    bool clamps_highlights_{};
    bool fresnel_primary_{}, fresnel_secondary_{};
    bool shadows_primary_{}, shadows_secondary_{}, shadows_alpha_{}, inverts_shadow_{};
};

} // namespace ravenemu::n3ds
