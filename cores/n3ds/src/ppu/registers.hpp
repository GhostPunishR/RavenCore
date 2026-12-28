#pragma once

#include <array>
#include <cstdint>

// Registres de l'image par leurs adresses physiques : réglages des écrans et
// registres externes du processeur graphique (GBATEK, « 3DS Video LCD Registers »
// et « 3DS GPU External Registers »).
namespace ravenemu::n3ds {

class VideoRegisters {
public:
    static constexpr std::uint32_t lcd_begin = 0x1020'2000;
    static constexpr std::uint32_t gpu_begin = 0x1040'0000;
    static constexpr std::uint32_t block_size = 0x1000;

    // Registre de 32 bits à cette adresse, ou nullptr.
    [[nodiscard]] std::uint32_t* find(std::uint32_t address) noexcept {
        if (address % 4U != 0) return nullptr;
        if (address - lcd_begin < block_size) return &lcd_[(address - lcd_begin) / 4U];
        if (address - gpu_begin < block_size) return &gpu_[(address - gpu_begin) / 4U];
        return nullptr;
    }
    [[nodiscard]] std::uint32_t& lcd(std::uint32_t offset) noexcept { return lcd_[offset / 4U]; }
    [[nodiscard]] std::uint32_t lcd(std::uint32_t offset) const noexcept { return lcd_[offset / 4U]; }
    [[nodiscard]] std::uint32_t& gpu(std::uint32_t offset) noexcept { return gpu_[offset / 4U]; }
    [[nodiscard]] std::uint32_t gpu(std::uint32_t offset) const noexcept { return gpu_[offset / 4U]; }

    template <class Archive>
    void serialize(Archive& archive) { archive(lcd_, gpu_); }

private:
    std::array<std::uint32_t, block_size / 4U> lcd_{};
    std::array<std::uint32_t, block_size / 4U> gpu_{};
};

} // namespace ravenemu::n3ds
