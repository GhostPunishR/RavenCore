#include "cartridge/save_memory.hpp"

namespace ravenemu::n64 {

SaveMemory::SaveMemory(std::span<std::uint8_t, SaveData::cartridge_size> bytes, SaveType type) noexcept
    : bytes_(bytes), chip_(Chip::none), flash_(bytes) {
    if (type == SaveType::automatic) chip_ = Chip::unknown;
    if (type == SaveType::sram) chip_ = Chip::sram;
    if (type == SaveType::flash) chip_ = Chip::flash;
}

void SaveMemory::read(std::uint32_t address, std::span<std::uint8_t> target) const noexcept {
    if (chip_ == Chip::flash) {
        flash_.read(address, target);
        return;
    }
    for (std::size_t i = 0; i < target.size(); ++i) target[i] = bytes_[sram_offset(address + static_cast<std::uint32_t>(i))];
}

void SaveMemory::write(std::uint32_t address, std::span<const std::uint8_t> source) noexcept {
    if (chip_ == Chip::flash) {
        flash_.write(address, source);
        return;
    }
    if (chip_ == Chip::none) return;
    chip_ = Chip::sram;
    for (std::size_t i = 0; i < source.size(); ++i) bytes_[sram_offset(address + static_cast<std::uint32_t>(i))] = source[i];
}

void SaveMemory::write_word(std::uint32_t address, std::uint32_t value) noexcept {
    const bool command = (address & command_register) != 0;
    if (chip_ == Chip::unknown && command && Flash::is_command(value)) chip_ = Chip::flash;
    if (chip_ == Chip::flash) {
        if (command) flash_.command(value);
        else flash_.clear_status();
    } else if (chip_ != Chip::none) {
        // Un mot isolé ne suffit pas à reconnaître une SRAM, mais elle le garde.
        for (std::uint32_t i = 0; i < 4; ++i) bytes_[sram_offset(address + i)] = static_cast<std::uint8_t>(value >> (24U - 8U * i));
    }
}

} // namespace ravenemu::n64
