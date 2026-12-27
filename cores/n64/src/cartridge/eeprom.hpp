#pragma once

#include "cartridge/save_data.hpp"
#include "serial/joybus.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

// L'EEPROM d'une cartouche, au bout du bus des manettes. Elle se lit et s'écrit
// par blocs de 8 octets. Une puce de la console est occupée quelques
// millisecondes après une écriture ; celle-ci a fini tout de suite.
namespace ravenemu::n64 {

class Eeprom {
public:
    enum class Size : std::uint8_t { absent, kbit4, kbit16 };

    Eeprom(std::span<std::uint8_t, SaveData::eeprom_size> bytes, Size size) noexcept : bytes_(bytes), size_(size) {}

    [[nodiscard]] JoybusReply answer(std::span<const std::uint8_t> sent) noexcept {
        if (size_ == Size::absent) return {};
        switch (static_cast<JoybusCommand>(sent[0])) {
        case JoybusCommand::identify:
        case JoybusCommand::reset: return {0x00, static_cast<std::uint8_t>(size_ == Size::kbit16 ? 0xC0 : 0x80), 0x00};
        case JoybusCommand::read_eeprom: {
            if (sent.size() < 2) return {};
            JoybusReply reply;
            reply.length = block_size;
            std::ranges::copy(block(sent[1]), reply.bytes.begin());
            return reply;
        }
        case JoybusCommand::write_eeprom:
            if (sent.size() < 2 + block_size) return {};
            std::ranges::copy(sent.subspan(2, block_size), block(sent[1]).begin());
            return {0x00};
        default: return {};
        }
    }

private:
    static constexpr std::size_t block_size = 8;
    static_assert(SaveData::eeprom_size == 256 * block_size, "un numéro de bloc tient sur un octet");

    [[nodiscard]] std::span<std::uint8_t> block(std::uint8_t number) const noexcept { return bytes_.subspan(number * block_size, block_size); }

    std::span<std::uint8_t, SaveData::eeprom_size> bytes_;
    Size size_;
};

} // namespace ravenemu::n64
