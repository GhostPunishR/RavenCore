#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Ce qui reste quand la console est éteinte : la puce de sauvegarde de la
// cartouche, son horloge et les Controller Paks. Tout tient dans un seul bloc de taille fixe,
// que l'hôte garde dans un fichier ; les puces émulées travaillent dedans.
//
// Le type de puce ne se connaît souvent qu'une fois le jeu lancé : chacune a donc
// sa place, dans l'ordre des octets de la console.
namespace ravenemu::n64 {

class SaveData {
public:
    static constexpr std::size_t eeprom_size = 2048;                // 16 Kbit ; une puce de 4 Kbit en occupe le quart
    static constexpr std::size_t pak_size = std::size_t{32} * 1024; // un Controller Pak
    static constexpr std::size_t pak_count = 4;
    static constexpr std::size_t cartridge_size = std::size_t{128} * 1024; // SRAM ou FlashRAM
    static constexpr std::size_t clock_size = 32;
    static constexpr std::size_t cartridge_start = eeprom_size + pak_count * pak_size;
    static constexpr std::size_t clock_start = cartridge_start + cartridge_size;
    static constexpr std::size_t size = clock_start + clock_size;

    // Des puces vierges, une horloge à l'heure et quatre Controller Paks formatés,
    // prêts à servir.
    SaveData() noexcept;

    [[nodiscard]] std::span<std::uint8_t, size> bytes() noexcept { return bytes_; }
    [[nodiscard]] std::span<std::uint8_t, eeprom_size> eeprom() noexcept { return bytes().first<eeprom_size>(); }
    [[nodiscard]] std::span<std::uint8_t, pak_size> pak(std::size_t port) noexcept {
        return bytes().subspan(eeprom_size + port * pak_size).first<pak_size>();
    }
    [[nodiscard]] std::span<std::uint8_t, cartridge_size> cartridge() noexcept { return bytes().subspan<cartridge_start, cartridge_size>(); }
    [[nodiscard]] std::span<std::uint8_t, clock_size> clock() noexcept { return bytes().subspan<clock_start, clock_size>(); }

    template <class Archive>
    void serialize(Archive& archive) { archive(bytes_); }

private:
    std::array<std::uint8_t, size> bytes_;
};

} // namespace ravenemu::n64
