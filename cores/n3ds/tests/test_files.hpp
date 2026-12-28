#pragma once

#include "cartridge/program.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

// Fichiers 3DS écrits de toutes pièces pour les tests.
namespace ravenemu::n3ds::testing {

using Bytes = std::vector<std::uint8_t>;

inline void put(Bytes& bytes, std::size_t offset, std::uint64_t value, unsigned size = 4) {
    if (bytes.size() < offset + size) bytes.resize(offset + size);
    for (unsigned index = 0; index < size; ++index) bytes[offset + index] = static_cast<std::uint8_t>(value >> (8U * index));
}
inline void put(Bytes& bytes, std::size_t offset, std::string_view text) {
    for (std::size_t index = 0; index < text.size(); ++index) put(bytes, offset + index, static_cast<std::uint8_t>(text[index]), 1);
}
inline void put(Bytes& bytes, std::size_t offset, std::span<const std::uint8_t> input) {
    if (bytes.size() < offset + input.size()) bytes.resize(offset + input.size());
    std::ranges::copy(input, bytes.begin() + static_cast<std::ptrdiff_t>(offset));
}
inline Bytes words(std::initializer_list<std::uint32_t> values) {
    Bytes bytes;
    for (const auto value : values) put(bytes, bytes.size(), value);
    return bytes;
}

struct Relocations {
    Bytes absolute;  // paires de demi-mots : sauter, ajuster
    Bytes relative;
};

struct Homebrew {
    Bytes code;
    Bytes read_only;
    Bytes data;
    std::uint32_t bss{};
    Relocations relocations[3];
    Bytes romfs;
};

inline Bytes make_3dsx(const Homebrew& homebrew) {
    Bytes file;
    put(file, 0, "3DSX");
    put(file, 4, 0x2c, 2);
    put(file, 6, 8, 2);
    put(file, 0x10, homebrew.code.size());
    put(file, 0x14, homebrew.read_only.size());
    put(file, 0x18, homebrew.data.size() + homebrew.bss);
    put(file, 0x1c, homebrew.bss);
    for (std::size_t index = 0; index < 3; ++index) {
        put(file, 0x2c + index * 8, homebrew.relocations[index].absolute.size() / 4);
        put(file, 0x30 + index * 8, homebrew.relocations[index].relative.size() / 4);
    }
    for (const auto* part : {&homebrew.code, &homebrew.read_only, &homebrew.data}) put(file, file.size(), std::span{*part});
    for (const auto& table : homebrew.relocations) {
        put(file, file.size(), std::span{table.absolute});
        put(file, file.size(), std::span{table.relative});
    }
    if (!homebrew.romfs.empty()) {
        put(file, 0x28, file.size());
        put(file, file.size(), std::span{homebrew.romfs});
    }
    return file;
}

struct Game {
    Bytes code;       // les pages du code, des constantes et des données
    bool compressed{};
    std::uint32_t code_size{};
    std::uint32_t read_only_size{};
    std::uint32_t data_size{};
    std::uint32_t bss{};
    Bytes files;      // niveau 3 du RomFS
};

inline constexpr std::uint64_t game_id = 0x0004'0000'0123'4500;

// NCCH sans chiffrement : en-tête, en-tête étendu, ExeFS à 0xA00, puis RomFS.
inline Bytes make_ncch(const Game& game) {
    constexpr std::size_t exefs = 0xa00;
    Bytes file(exefs + 0x200);
    put(file, 0x100, "NCCH");
    put(file, 0x118, game_id, 8);
    put(file, 0x180, 0x400);
    put(file, 0x200, "RAVEN");
    put(file, 0x20d, game.compressed ? 1 : 0, 1);
    std::uint32_t address = code_area_begin;
    put(file, 0x21c, 0x4000);
    for (const auto& [field, size] : {std::pair{0x210, game.code_size}, std::pair{0x220, game.read_only_size}, std::pair{0x230, game.data_size}}) {
        put(file, static_cast<std::size_t>(field), address);
        put(file, static_cast<std::size_t>(field) + 4, page_aligned(size) / page_size);
        put(file, static_cast<std::size_t>(field) + 8, size);
        address += static_cast<std::uint32_t>(page_aligned(size));
    }
    put(file, 0x23c, game.bss);
    put(file, 0x400, game_id, 8);
    put(file, 0x40e, 0x20, 1);  // 96 Mio
    put(file, 0x40f, 0x18, 1);
    put(file, exefs, ".code");
    put(file, exefs + 12, game.code.size());
    put(file, exefs + 0x200, std::span{game.code});
    file.resize((file.size() + 0x1ff) & ~std::size_t{0x1ff});
    put(file, 0x1a0, exefs / 0x200);
    put(file, 0x1a4, (file.size() - exefs) / 0x200);
    if (!game.files.empty()) {
        const auto romfs = file.size();
        put(file, romfs, "IVFC");
        put(file, romfs + 4, 0x10000);
        put(file, romfs + 8, 0x20);
        put(file, romfs + 0x44, game.files.size(), 8);
        put(file, romfs + 0x4c, 12);
        put(file, romfs + 0x1000, std::span{game.files});
        file.resize((file.size() + 0x1ff) & ~std::size_t{0x1ff});
        put(file, 0x1b0, romfs / 0x200);
        put(file, 0x1b4, (file.size() - romfs) / 0x200);
    }
    return file;
}

inline Bytes make_ncsd(const Bytes& game) {
    Bytes file(0x4000);
    put(file, 0x100, "NCSD");
    put(file, 0x120, file.size() / 0x200);
    put(file, 0x124, game.size() / 0x200);
    put(file, file.size(), std::span{game});
    return file;
}

} // namespace ravenemu::n3ds::testing
