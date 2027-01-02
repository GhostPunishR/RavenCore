#pragma once

#include "memory/physical_memory.hpp"
#include "ppu/raster/texture_decoder.hpp"

#include <array>
#include <cstdint>
#include <vector>

// Pavés de texture déjà lus. Le programme récrit ses textures sans le dire : après
// chaque vidage, un pavé n'est repris que si ses octets n'ont pas changé.
namespace ravenemu::n3ds {

class TextureCache {
public:
    explicit TextureCache(PhysicalMemory& memory) : memory_(memory), entries_(entry_count) {}

    void invalidate() noexcept;
    struct Tile {
        TexelTile texels{};
        bool uniform{true};  // tous les texels sont égaux
    };
    // Pavé lu à cette adresse, valable jusqu'à la lecture suivante ; ce qui sort de la
    // mémoire est transparent.
    [[nodiscard]] const Tile& tile(std::uint32_t address, TextureFormat format) {
        auto& entry = entries_[(address >> 5U) * 0x9e37'79b1U >> (32U - entry_bits)];
        if (entry.address != address || entry.format != format || entry.generation != generation_) [[unlikely]]
            load(entry, address, format);
        return entry.tile;
    }

private:
    static constexpr unsigned entry_bits = 11;
    static constexpr std::uint32_t entry_count = 1U << entry_bits;
    struct Entry {
        std::uint32_t address{};
        std::uint32_t generation{};
        TextureFormat format{};
        Tile tile;
        std::array<std::uint8_t, largest_tile> bytes{};
    };
    void load(Entry& entry, std::uint32_t address, TextureFormat format);

    PhysicalMemory& memory_;
    std::vector<Entry> entries_;
    std::uint32_t generation_{1};
};

} // namespace ravenemu::n3ds
