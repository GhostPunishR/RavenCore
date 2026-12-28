#pragma once

#include "ppu/gpu_registers.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/shared_table.hpp"

#include <array>
#include <cmath>
#include <cstdint>

// Quatrième unité de texture : elle n'a pas d'image, elle calcule sa couleur à partir
// des coordonnées et de tables (GBATEK, « Procedural Texture »).
namespace ravenemu::n3ds {

class ProceduralTexture {
public:
    // `position` : registre de rang, table et entrée.
    void write_table(std::uint32_t position, std::uint32_t value);
    void configure(const GpuRegisters& registers) noexcept;

    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] std::size_t coordinates() const noexcept { return coordinates_; }
    [[nodiscard]] bool needs_footprint() const noexcept { return has_levels_; }
    [[nodiscard]] float width() const noexcept { return static_cast<float>(width_); }

    // `footprint` : couleurs parcourues d'un pixel au suivant.
    void sample(const FragmentBatch& batch, const PerFragment<float>& footprint, FragmentMask mask, ColorBatch& output) const noexcept;

    // Le reste se relit dans les registres.
    template <class Archive>
    void serialize(Archive& archive) { archive(tables_); }

private:
    enum class Clamp : std::uint8_t { zero, edge, repeat, mirror, pulse };
    enum class Shape : std::uint8_t { u, u2, v, v2, sum, square_sum, radius, minimum, maximum, rounded_maximum };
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
    using Table = std::array<Entry, 128>;
    struct Direction {
        Clamp clamp{};
        std::uint8_t shift{};
        float amplitude{}, frequency{}, phase{};
    };
    using Channels = std::array<float, 4>;
    struct Tables {
        template <class Archive>
        void serialize(Archive& archive) {
            archive(noise, rgb_map, alpha_map, colors, differences);
            for (const auto* table : {&colors, &differences})
                for (const auto& color : *table)
                    for (const auto channel : color) archive.require(std::abs(channel) <= 512);
        }

        Table noise{}, rgb_map{}, alpha_map{};
        std::array<Channels, 256> colors{}, differences{};
    };

    [[nodiscard]] static float read(const Table& table, float place) noexcept;
    [[nodiscard]] float noise(float u, float v) const noexcept;
    [[nodiscard]] static float shifted(float position, float other, const Direction& direction) noexcept;
    [[nodiscard]] static float wrapped(float position, Clamp clamp) noexcept;
    [[nodiscard]] static float shape(Shape shape, float u, float v) noexcept;
    [[nodiscard]] Channels color(float place, std::uint32_t level) const noexcept;

    SharedTable<Tables> tables_;

    bool enabled_{};
    std::size_t coordinates_{};
    Direction u_, v_;
    Shape rgb_shape_{}, alpha_shape_{};
    bool separate_alpha_{}, noisy_{};
    bool linear_{}, has_levels_{}, between_levels_{};
    std::uint32_t width_{};
    float bias_{}, first_level_{}, last_level_{};
    std::array<std::uint8_t, 8> offsets_{};
};

} // namespace ravenemu::n3ds
