#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// RI (0x04700000) et les registres des puces RDRAM (0x03F00000). Leur réglage
// se fait au démarrage et ne change rien pour un jeu : ils sont gardés pour
// être relus. RI_SELECT non nul dit au programme de démarrage de la cartouche
// que la mémoire est déjà réglée.
namespace ravenemu::n64 {

class RdramInterface {
public:
    RdramInterface() noexcept {
        interface_[0] = 0x0E;       // RI_MODE
        interface_[1] = 0x40;       // RI_CONFIG
        interface_[3] = 0x14;       // RI_SELECT
        interface_[4] = 0x00063634; // RI_REFRESH
    }

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept { return interface_[(address >> 2U) & 7U]; }
    void write(std::uint32_t address, std::uint32_t value) noexcept { interface_[(address >> 2U) & 7U] = value; }

    [[nodiscard]] std::uint32_t read_chip(std::uint32_t address) const noexcept { return chip_[(address >> 2U) & 15U]; }
    void write_chip(std::uint32_t address, std::uint32_t value) noexcept { chip_[(address >> 2U) & 15U] = value; }

    template <class Archive>
    void serialize(Archive& archive) { archive(interface_, chip_); }

private:
    std::array<std::uint32_t, 8> interface_{};
    std::array<std::uint32_t, 16> chip_{};
};

} // namespace ravenemu::n64
