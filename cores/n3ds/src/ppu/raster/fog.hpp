#pragma once

#include "ppu/gpu_registers.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/shared_table.hpp"

#include <array>
#include <cmath>
#include <cstdint>

// Brouillard : une table donne, selon la profondeur, la part de la couleur qui reste
// visible (GBATEK, « GPUREG_FOG_LUT_DATA »), ou bien une droite (3dbrew,
// « GPUREG_FOG_LINEAR_SLOPE »).
namespace ravenemu::n3ds {

class Fog {
public:
    static constexpr std::uint32_t table_size = 128;

    void write_table(std::uint32_t index, std::uint32_t value);
    void configure(const GpuRegisters& registers) noexcept;
    [[nodiscard]] bool enabled() const noexcept { return mode_ != Mode::none; }
    void apply(const FragmentBatch& batch, ColorBatch& colors) const noexcept;

    // Le reste se relit dans les registres.
    template <class Archive>
    void serialize(Archive& archive) { archive(table_); }

private:
    enum class Mode : std::uint8_t { none = 0, line = 1, table = 5 };
    struct Entry {
        static constexpr float largest = 4;  // plus que toute valeur écrite par un programme
        template <class Archive>
        void serialize(Archive& archive) {
            archive(value, difference);
            archive.require(std::abs(value) <= largest && std::abs(difference) <= largest);
        }

        float value{};
        float difference{};
    };
    // Part de la couleur à cette profondeur.
    [[nodiscard]] float on_table(float depth) const noexcept;
    [[nodiscard]] float on_line(float depth) const noexcept { return slope_ * depth + offset_; }

    SharedTable<std::array<Entry, table_size>> table_;
    Color color_{};
    Mode mode_{};
    float slope_{};
    float offset_{};
    bool flipped_{};
};

} // namespace ravenemu::n3ds
