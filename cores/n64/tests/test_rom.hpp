#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// De quoi écrire de petits programmes MIPS dans les tests, et une cartouche
// faite pour eux : son programme de démarrage est écrit ici. Rien du moteur :
// l'essai du cœur Libretro s'en sert aussi.
namespace ravenemu::n64::testing {

inline void put32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned byte = 0; byte < 4; ++byte) bytes[at + byte] = static_cast<std::uint8_t>(value >> (24U - 8U * byte));
}

namespace mips {

constexpr std::uint32_t nop = 0;
constexpr std::uint32_t eret = 0x42000018;

// Instruction à trois registres du groupe SPECIAL.
constexpr std::uint32_t special(unsigned function, unsigned rd, unsigned rs, unsigned rt, unsigned shift = 0) {
    return (rs << 21U) | (rt << 16U) | (rd << 11U) | (shift << 6U) | function;
}
// Instruction à valeur immédiate, branchements et accès mémoire compris.
constexpr std::uint32_t immediate(unsigned code, unsigned rt, unsigned rs, int value) {
    return (code << 26U) | (rs << 21U) | (rt << 16U) | (static_cast<std::uint32_t>(value) & 0xFFFFU);
}
constexpr std::uint32_t lui(unsigned rt, std::uint32_t value) { return immediate(0x0F, rt, 0, static_cast<int>(value)); }
constexpr std::uint32_t ori(unsigned rt, unsigned rs, std::uint32_t value) { return immediate(0x0D, rt, rs, static_cast<int>(value)); }
constexpr std::uint32_t addiu(unsigned rt, unsigned rs, int value) { return immediate(0x09, rt, rs, value); }
constexpr std::uint32_t lw(unsigned rt, unsigned base, int offset) { return immediate(0x23, rt, base, offset); }
constexpr std::uint32_t sw(unsigned rt, unsigned base, int offset) { return immediate(0x2B, rt, base, offset); }
constexpr std::uint32_t beq(unsigned rs, unsigned rt, int offset) { return immediate(0x04, rt, rs, offset); }
constexpr std::uint32_t mtc0(unsigned rt, unsigned rd) { return 0x40800000U | (rt << 16U) | (rd << 11U); }
constexpr std::uint32_t mfc0(unsigned rt, unsigned rd) { return 0x40000000U | (rt << 16U) | (rd << 11U); }
// Opération flottante : format 16 (simple), 17 (double), 20 (mot), 21 (long).
constexpr std::uint32_t cop1(unsigned format, unsigned function, unsigned fd, unsigned fs, unsigned ft = 0) {
    return 0x44000000U | (format << 21U) | (ft << 16U) | (fs << 11U) | (fd << 6U) | function;
}

} // namespace mips

// Cartouche de test. `boot` est placé à 0x40, où le démarrage saute ; il tourne
// dans la DMEM du RSP, à 0xA4000040. Vide, c'est une boucle sans fin.
inline std::vector<std::uint8_t> build_rom(const std::vector<std::uint32_t>& boot = {}, char region = 'E', std::size_t size = 0x2000) {
    std::vector<std::uint8_t> rom(size);
    put32(rom, 0x00, 0x80371240);
    put32(rom, 0x08, 0x80000400);
    const std::string_view title{"RAVEN TEST"};
    for (std::size_t i = 0; i < title.size(); ++i) rom[0x20 + i] = static_cast<std::uint8_t>(title[i]);
    rom[0x3B] = 'N';
    rom[0x3C] = 'R';
    rom[0x3D] = 'T';
    rom[0x3E] = static_cast<std::uint8_t>(region);
    std::size_t at = 0x40;
    for (const auto word : boot) {
        put32(rom, at, word);
        at += 4;
    }
    put32(rom, at, mips::beq(0, 0, -1));
    // De quoi reconnaître chaque octet du reste de la cartouche.
    for (std::size_t i = 0x1000; i < size; ++i) rom[i] = static_cast<std::uint8_t>(i ^ (i >> 8U));
    return rom;
}

} // namespace ravenemu::n64::testing
