#pragma once

#include "input/controller.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// La PIF : un petit processeur à part, qui surveille le démarrage et parle aux
// manettes. Le jeu lui laisse des commandes dans ses 64 octets de RAM ; le
// dernier octet dit quoi en faire. Sa ROM de démarrage n'est pas émulée : elle
// appartient à Nintendo, et machine/direct_boot.cpp en refait l'effet.
namespace ravenemu::n64 {

class PeripheralChip {
public:
    static constexpr std::size_t ram_size = 64;
    static constexpr std::size_t port_count = 4;

    std::array<ControllerState, port_count> controllers{};

    [[nodiscard]] std::span<std::uint8_t, ram_size> ram() noexcept { return ram_; }

    // Le jeu vient d'écrire dans la RAM : exécute l'octet de commande.
    void written() noexcept;
    // Le jeu va relire la RAM : si elle décrit des échanges avec les manettes,
    // c'est maintenant qu'ils ont lieu.
    void before_read() noexcept;

private:
    static constexpr std::uint8_t run_exchanges = 0x01;
    static constexpr std::uint8_t acknowledge_checksum = 0x20;
    static constexpr std::uint8_t clear_ram = 0x40;

    void exchange(std::size_t channel, std::size_t header, std::size_t sent, std::size_t expected) noexcept;

    std::array<std::uint8_t, ram_size> ram_{};
    bool exchanges_ready_ = false;
};

} // namespace ravenemu::n64
