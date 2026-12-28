#include "ppu/raster/fog.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace reg = gpu_register;

namespace {

// Nombre signé sur 16 bits, dont 11 après la virgule.
[[nodiscard]] float fixed11(std::uint32_t value) noexcept { return static_cast<float>(static_cast<std::int16_t>(value)) / 2048.0F; }

} // namespace

void Fog::write_table(std::uint32_t index, std::uint32_t value) {
    // Valeur sur 11 bits, puis écart signé sur 13 bits avec l'entrée suivante.
    const auto difference = static_cast<std::int32_t>(value << 19U) >> 19;
    table_.edit()[index % table_size] = {static_cast<float>(value >> 13U & 0x7ffU) / 2047.0F, static_cast<float>(difference) / 2047.0F};
}

void Fog::configure(const GpuRegisters& registers) noexcept {
    const auto config = registers[reg::combiner_buffer];
    const auto mode = static_cast<Mode>(config & 7U);
    mode_ = mode == Mode::line || mode == Mode::table ? mode : Mode::none;
    slope_ = fixed11(registers[reg::fog_slope]);
    offset_ = fixed11(registers[reg::fog_offset]);
    flipped_ = (config >> 16U & 1U) != 0;
    color_ = color_of(registers[reg::fog_color]);
}

float Fog::on_table(float depth) const noexcept {
    const auto place = std::clamp(depth, 0.0F, 1.0F) * static_cast<float>(table_size);
    const auto number = std::min(static_cast<std::uint32_t>(place), table_size - 1U);
    const auto& entry = (*table_)[number];
    return entry.value + entry.difference * (place - static_cast<float>(number));
}

void Fog::apply(const FragmentBatch& batch, ColorBatch& colors) const noexcept {
    PerFragment<std::uint32_t> shares{};
    for (std::uint32_t index = 0; index < batch.count; ++index) {
        const auto depth = flipped_ ? 1.0F - batch.depth[index] : batch.depth[index];
        const auto share = mode_ == Mode::table ? on_table(depth) : on_line(depth);
        shares[index] = static_cast<std::uint32_t>(std::clamp(share, 0.0F, 1.0F) * 255.0F + 0.5F);
    }
    const std::array<std::uint32_t, 3> fog{color_.red, color_.green, color_.blue};
    for (std::size_t channel = 0; channel < 3; ++channel) {
        auto* values = colors.channel(channel);
        for (std::size_t index = 0; index < batch_size; ++index)
            values[index] = static_cast<std::uint8_t>(scale_byte(values[index] * shares[index] + fog[channel] * (255U - shares[index])));
    }
}

} // namespace ravenemu::n3ds
