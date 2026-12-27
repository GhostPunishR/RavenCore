#pragma once

#include "cartridge/eeprom.hpp"
#include "cartridge/real_time_clock.hpp"
#include "cartridge/save_data.hpp"
#include "serial/controller_port.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// La PIF : un petit processeur à part, qui surveille le démarrage et parle aux
// manettes, à l'EEPROM et à l'horloge de la cartouche. Le jeu lui laisse des commandes dans
// ses 64 octets de RAM ; le dernier octet dit quoi en faire. Sa ROM de démarrage
// n'est pas émulée : elle appartient à Nintendo, et machine/direct_boot.cpp en
// refait l'effet.
namespace ravenemu::n64 {

class PeripheralChip {
public:
    static constexpr std::size_t ram_size = 64;
    static constexpr std::size_t port_count = 4;

    // `clock` : la cartouche a une horloge.
    PeripheralChip(SaveData& save, Eeprom::Size eeprom, const WallClock& wall_clock, bool clock) noexcept
        : ports_{ControllerPort{save.pak(0)}, ControllerPort{save.pak(1)}, ControllerPort{save.pak(2)}, ControllerPort{save.pak(3)}},
          eeprom_(save.eeprom(), eeprom), clock_(save.clock(), wall_clock, clock) {}

    [[nodiscard]] ControllerPort& port(std::size_t index) { return ports_.at(index); }
    [[nodiscard]] const ControllerPort& port(std::size_t index) const { return ports_.at(index); }

    [[nodiscard]] std::span<std::uint8_t, ram_size> ram() noexcept { return ram_; }

    // Le jeu vient d'écrire dans la RAM : exécute l'octet de commande.
    void written() noexcept;
    // Le jeu va relire la RAM : si elle décrit des échanges avec les manettes,
    // c'est maintenant qu'ils ont lieu.
    void before_read() noexcept;

    template <class Archive>
    void serialize(Archive& archive) { archive(ports_, ram_, exchanges_ready_); }

private:
    static constexpr std::uint8_t run_exchanges = 0x01;
    static constexpr std::uint8_t acknowledge_checksum = 0x20;
    static constexpr std::uint8_t clear_ram = 0x40;

    void exchange(std::size_t channel, std::size_t header, std::size_t sent, std::size_t expected) noexcept;

    std::array<ControllerPort, port_count> ports_;
    // Au bout du cinquième canal.
    Eeprom eeprom_;
    RealTimeClock clock_;
    std::array<std::uint8_t, ram_size> ram_{};
    bool exchanges_ready_ = false;
};

} // namespace ravenemu::n64
