#pragma once

#include "accessory_address.hpp"
#include "serial/peripheral_chip.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <vector>

// La PIF seule, sans console autour, pour parler aux appareils du bus des
// manettes comme le ferait un jeu.
namespace ravenemu::n64::testing {

using Bytes = std::vector<std::uint8_t>;

struct Reply {
    std::uint8_t error = 0; // les deux bits hauts de la longueur attendue
    Bytes bytes;
};

// La PIF seule, avec une manette dans la première prise.
struct JoybusHost {
    explicit JoybusHost(Eeprom::Size eeprom = Eeprom::Size::kbit4) : chip{*save, eeprom, wall_clock, false} { chip.port(0).set_controller({.connected = true}); }

    std::unique_ptr<SaveData> save = std::make_unique<SaveData>();
    Scheduler scheduler;
    WallClock wall_clock{scheduler};
    PeripheralChip chip;

    // Pose un échange sur un canal, le fait faire, et rend la réponse.
    Reply send(std::size_t channel, const Bytes& sent, std::size_t expected) {
        auto ram = chip.ram();
        std::ranges::fill(ram, std::uint8_t{0});
        std::size_t at = channel; // un zéro saute un canal
        ram[at++] = static_cast<std::uint8_t>(sent.size());
        ram[at++] = static_cast<std::uint8_t>(expected);
        std::ranges::copy(sent, ram.begin() + static_cast<std::ptrdiff_t>(at));
        at += sent.size();
        const std::size_t answer = at;
        ram[at + expected] = 0xFE;
        ram[63] = 1;
        chip.written();
        chip.before_read();
        Reply reply;
        reply.error = ram[channel + 1] & 0xC0U;
        reply.bytes.assign(ram.begin() + static_cast<std::ptrdiff_t>(answer), ram.begin() + static_cast<std::ptrdiff_t>(answer + expected));
        return reply;
    }
    std::uint8_t status() { return send(0, {0x00}, 3).bytes[2]; }
    // `address` porte déjà sa somme de contrôle (with_checksum).
    Reply read_pak(std::uint32_t address) { return send(0, {0x02, static_cast<std::uint8_t>(address >> 8U), static_cast<std::uint8_t>(address)}, 33); }
    Reply write_pak(std::uint32_t address, const Bytes& data) {
        Bytes sent{0x03, static_cast<std::uint8_t>(address >> 8U), static_cast<std::uint8_t>(address)};
        sent.insert(sent.end(), data.begin(), data.end());
        return send(0, sent, 1);
    }
};

inline Bytes counting(std::size_t count, std::uint8_t first = 0) {
    Bytes bytes(count);
    std::iota(bytes.begin(), bytes.end(), first);
    return bytes;
}

} // namespace ravenemu::n64::testing
