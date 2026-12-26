#pragma once

#include <array>
#include <cstdint>

// Puce de bande de base Mitsumi MM3155 du DS d'origine (GBATEK, « DS Wifi
// Baseband Chip (BB) ») : registres de 8 bits, d'indice 00h à 68h, lus et
// écrits par W_BB_CNT. Certains sont en lecture seule, les autres trous se
// lisent à 0. 4Dh (00h ou BFh) et 64h (FFh ou 3Fh) dépendent d'autres
// registres que GBATEK ne nomme pas : ils se lisent 00h et FFh.
namespace ravenemu::nds::wifi {

class Baseband {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(registers_);
    }

    [[nodiscard]] std::uint8_t read(unsigned index) const noexcept {
        switch (index) {
        case 0x00: return 0x6d;  // identifiant de la puce
        case 0x4d: return 0x00;
        case 0x5d: return 0x01;
        case 0x64: return 0xff;
        default: return writable(index) ? registers_[index] : 0U;
        }
    }
    void write(unsigned index, std::uint8_t value) noexcept {
        if (writable(index)) registers_[index] = value;
    }

private:
    static constexpr bool writable(unsigned index) noexcept {
        return (index >= 0x01 && index <= 0x0c) || (index >= 0x13 && index <= 0x15) || (index >= 0x1b && index <= 0x26) ||
               (index >= 0x28 && index <= 0x4c) || (index >= 0x4e && index <= 0x5c) || index == 0x62 || index == 0x63 ||
               index == 0x65 || index == 0x67 || index == 0x68;
    }

    std::array<std::uint8_t, 0x69> registers_{};
};

} // namespace ravenemu::nds::wifi
