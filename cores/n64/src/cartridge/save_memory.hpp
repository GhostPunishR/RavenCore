#pragma once

#include "cartridge/flash.hpp"
#include "cartridge/save_data.hpp"
#include "cartridge/save_type.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

// La puce de sauvegarde qui répond à 0x08000000 sur le bus de la cartouche : une
// SRAM ou une FlashRAM, jamais les deux. Sans indication, la première commande
// de FlashRAM ou la première écriture de données dit laquelle ; jusque-là, elle
// se lit comme une SRAM.
namespace ravenemu::n64 {

class SaveMemory {
public:
    static constexpr std::uint32_t first_address = 0x08000000;
    static constexpr std::uint32_t last_address = 0x0FFFFFFF;

    SaveMemory(std::span<std::uint8_t, SaveData::cartridge_size> bytes, SaveType type) noexcept;

    [[nodiscard]] static constexpr bool answers(std::uint32_t address) noexcept { return address >= first_address && address <= last_address; }
    [[nodiscard]] bool present() const noexcept { return chip_ != Chip::none; }

    // Une suite d'octets à partir de cette adresse, comme les copie un DMA.
    void read(std::uint32_t address, std::span<std::uint8_t> target) const noexcept;
    void write(std::uint32_t address, std::span<const std::uint8_t> source) noexcept;
    // Un mot écrit par le processeur lui-même.
    void write_word(std::uint32_t address, std::uint32_t value) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(chip_, flash_);
        archive.require(chip_ <= Chip::flash);
    }

private:
    enum class Chip : std::uint8_t { none, unknown, sram, flash };

    static constexpr std::uint32_t command_register = 0x00010000;

    // Une SRAM a jusqu'à quatre bancs de 32 Kio, un tous les 256 Kio.
    [[nodiscard]] static constexpr std::size_t sram_offset(std::uint32_t address) noexcept {
        return ((address >> 3U) & 0x18000U) | (address & 0x7FFFU);
    }

    std::span<std::uint8_t, SaveData::cartridge_size> bytes_;
    Chip chip_;
    Flash flash_;
};

} // namespace ravenemu::n64
