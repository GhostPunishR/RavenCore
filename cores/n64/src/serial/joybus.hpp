#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>

// Le bus série des manettes, où répondent aussi l'EEPROM et l'horloge de
// la cartouche : la console envoie quelques octets, l'appareil en renvoie d'autres.
namespace ravenemu::n64 {

enum class JoybusCommand : std::uint8_t {
    identify = 0x00,
    read_buttons = 0x01,
    read_accessory = 0x02,
    write_accessory = 0x03,
    read_eeprom = 0x04,
    write_eeprom = 0x05,
    identify_clock = 0x06,
    read_clock = 0x07,
    write_clock = 0x08,
    reset = 0xFF, // et s'identifie
};

// La réponse d'un appareil. Vide : il n'y en a pas, ou il ne connaît pas la
// commande.
struct JoybusReply {
    std::array<std::uint8_t, 37> bytes{}; // le micro envoie la plus longue
    std::size_t length = 0;

    JoybusReply() = default;
    JoybusReply(std::initializer_list<std::uint8_t> values) noexcept {
        for (const auto value : values) bytes[length++] = value;
    }
    [[nodiscard]] std::span<const std::uint8_t> view() const noexcept { return std::span{bytes}.first(length); }
};

} // namespace ravenemu::n64
