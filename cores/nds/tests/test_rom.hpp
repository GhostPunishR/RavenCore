#pragma once

#include "machine/machine.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

// ROM écrite pour les tests de la machine : en-tête, programme de l'ARM9 à
// 0x02000000 (ROM 0x200), programme de l'ARM7 à 0x037F8000 (ROM 0x400), CRC
// de l'en-tête. Démarrage direct.
namespace ravenemu::nds::testing {

constexpr std::uint32_t arm9_address = 0x0200'0000U;
constexpr std::uint32_t arm7_address = 0x037f'8000U;

inline void put32(std::vector<std::uint8_t>& rom, std::size_t at, std::uint32_t value) {
    for (unsigned byte = 0; byte < 4; ++byte) rom[at + byte] = static_cast<std::uint8_t>(value >> (8U * byte));
}

inline std::vector<std::uint8_t> build_test_rom(std::string_view game_code, std::initializer_list<std::uint32_t> arm9,
                                                std::initializer_list<std::uint32_t> arm7) {
    std::vector<std::uint8_t> rom(0x800);
    const std::string_view title{"RAVENTEST"};
    for (std::size_t index = 0; index < title.size(); ++index) rom[index] = static_cast<std::uint8_t>(title[index]);
    for (std::size_t index = 0; index < game_code.size(); ++index)
        rom[0x0c + index] = static_cast<std::uint8_t>(game_code[index]);
    const auto place = [&](std::size_t header, std::size_t offset, std::uint32_t address,
                           std::initializer_list<std::uint32_t> code) {
        put32(rom, header, static_cast<std::uint32_t>(offset));
        put32(rom, header + 4, address);
        put32(rom, header + 8, address);
        put32(rom, header + 12, static_cast<std::uint32_t>(code.size() * 4));
        for (const auto word : code) {
            put32(rom, offset, word);
            offset += 4;
        }
    };
    place(0x20, 0x200, arm9_address, arm9);
    place(0x30, 0x400, arm7_address, arm7);
    const auto crc = crc16(std::span<const std::uint8_t>{rom}.first(0x15e));
    rom[0x15e] = static_cast<std::uint8_t>(crc);
    rom[0x15f] = static_cast<std::uint8_t>(crc >> 8U);
    return rom;
}

inline std::uint32_t main_word(Machine& machine, std::uint32_t address) { return load(machine.hw.memory.main(address), 4); }

} // namespace ravenemu::nds::testing
