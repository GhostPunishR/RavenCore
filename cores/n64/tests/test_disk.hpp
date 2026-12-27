#pragma once

#include "test_rom.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// Un disque 64DD de test, de type 0, écrit bloc par bloc à partir de la
// description publique du format. Rien du moteur : l'essai du cœur Libretro s'en
// sert aussi.
namespace ravenemu::n64::testing {

inline constexpr std::size_t disk_image_size = 0x3DEC800;
inline constexpr std::uint32_t japanese_disk = 0xE848D316;
inline constexpr std::uint32_t american_disk = 0x2263EE56;
inline constexpr std::uint32_t development_disk = 0;
// Les seuls blocs qu'un jeu peut écrire sur un disque de type 0.
inline constexpr std::size_t first_written_block = 1442;
inline constexpr std::size_t written_size = 38'444'480;

// Les zones d'un disque de type 0, dans l'ordre des blocs : nombre de blocs, et
// taille de leurs secteurs.
struct TestZone {
    std::size_t blocks, sector;
};
inline constexpr std::array<TestZone, 16> test_zones{{{292, 232}, {292, 216}, {274, 208}, {292, 208}, {292, 216}, {274, 192}, {274, 176}, {274, 160},
                                                      {274, 144}, {204, 128}, {204, 112}, {274, 128}, {274, 144}, {274, 160}, {274, 176}, {274, 192}}};

struct TestBlock {
    std::size_t offset, sector;
};
constexpr TestBlock test_block(std::size_t block) {
    TestBlock found{0, 0};
    for (const auto& zone : test_zones) {
        found.sector = zone.sector;
        if (block < zone.blocks) break;
        found.offset += zone.blocks * zone.sector * 85;
        block -= zone.blocks;
    }
    found.offset += block * found.sector * 85;
    return found;
}

// Ce que contient chaque octet au-delà de la description.
constexpr std::uint8_t disk_byte(std::size_t block, std::size_t offset) { return static_cast<std::uint8_t>(block * 7U + offset + (offset >> 8U)); }

inline constexpr std::uint32_t disk_program_address = 0x80000400;

// `program` est placé au début du bloc 24, le premier que lance le lecteur, et
// suivi d'une boucle sans fin.
inline std::vector<std::uint8_t> build_disk(std::uint32_t region = japanese_disk, const std::vector<std::uint32_t>& program = {}, unsigned loaded_blocks = 2) {
    std::vector<std::uint8_t> image(disk_image_size);
    for (std::size_t block = 24; block < 4316; ++block) {
        const auto place = test_block(block);
        for (std::size_t i = 0; i < place.sector * 85; ++i) image[place.offset + i] = disk_byte(block, i);
    }
    const bool development = region == development_disk;
    const std::size_t sector = development ? 192 : 232;
    // Douze pistes défectueuses par bande, dix sur un disque de développement :
    // les rangs 1, 4, 7…
    const std::size_t defects = development ? 10 : 12;
    std::vector<std::uint8_t> description(232);
    put32(description, 0x00, region);
    description[0x04] = 0x10;
    description[0x07] = static_cast<std::uint8_t>(loaded_blocks);
    for (std::size_t band = 0; band < 16; ++band) {
        description[0x08 + band] = static_cast<std::uint8_t>((band + 1) * defects);
        for (std::size_t i = 0; i < defects; ++i) description[0x20 + band * defects + i] = static_cast<std::uint8_t>(1 + 3 * i);
    }
    put32(description, 0x18, 0xFFFFFFFF);
    put32(description, 0x1C, disk_program_address);
    for (const std::size_t block : {0U, 1U, 8U, 9U}) {
        const std::size_t start = test_block(block + (development ? 2U : 0U)).offset;
        for (std::size_t i = 0; i < 85 * sector; ++i) image[start + i] = description[i % sector];
    }
    const std::string_view identity{"DRTJ"};
    for (std::size_t block = 14; block < 16; ++block)
        for (std::size_t i = 0; i < 85 * 232; ++i) image[test_block(block).offset + i] = i % 232 < 4 ? static_cast<std::uint8_t>(identity[i % 232]) : std::uint8_t{0};
    std::size_t at = test_block(24).offset;
    for (const auto word : program) {
        put32(image, at, word);
        at += 4;
    }
    put32(image, at, mips::beq(0, 0, -1));
    put32(image, at + 4, mips::nop);
    return image;
}

} // namespace ravenemu::n64::testing
