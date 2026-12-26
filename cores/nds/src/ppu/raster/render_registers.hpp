#pragma once

#include <array>
#include <cstdint>

// Registres du rendu 3D (GBATEK, « DS 3D I/O Map », « DS 3D Rear-Plane », «
// DS 3D Toon, Edge, Fog, Alpha-Blending, Anti-Aliasing ») : 0x04000320 à
// 0x040003BF, en écriture seule, sauf RDLINES_COUNT. Le rendu les lit à
// chaque image.
namespace ravenemu::nds {

struct RenderRegisters {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(words);
    }
    std::array<std::uint32_t, 0xa0 / 4> words{};  // 0x320 à 0x3BF

    // `offset` depuis 0x04000320.
    void write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) noexcept {
        auto& word = words[offset / 4];
        word = (word & ~mask) | (value & mask);
    }
    [[nodiscard]] std::uint32_t word(std::uint32_t address) const noexcept { return words[(address - 0x320U) / 4]; }
    [[nodiscard]] std::uint32_t clear_color() const noexcept { return word(0x350); }   // CLEAR_COLOR
    [[nodiscard]] std::uint32_t clear_depth() const noexcept { return word(0x354) & 0x7fffU; }  // CLEAR_DEPTH
    [[nodiscard]] std::uint32_t alpha_test() const noexcept { return word(0x340) & 31U; }  // ALPHA_TEST_REF
    // EDGE_COLOR : couleur `index` (0 à 7), en BGR555.
    [[nodiscard]] std::uint16_t edge_color(unsigned index) const noexcept {
        return static_cast<std::uint16_t>((word(0x330 + (index / 2) * 4) >> ((index & 1U) * 16U)) & 0x7fffU);
    }
    [[nodiscard]] std::uint32_t fog_color() const noexcept { return word(0x358) & 0x1f'7fffU; }  // FOG_COLOR : couleur, alpha
    [[nodiscard]] std::uint32_t fog_offset() const noexcept { return word(0x35c) & 0x7fffU; }   // FOG_OFFSET
    // FOG_TABLE : densité `index` (0 à 31), 7 bits.
    [[nodiscard]] std::uint32_t fog_density(unsigned index) const noexcept {
        return (word(0x360 + (index / 4) * 4) >> ((index & 3U) * 8U)) & 0x7fU;
    }
    // TOON_TABLE : couleur `index` (0 à 31), en BGR555.
    [[nodiscard]] std::uint16_t toon_color(unsigned index) const noexcept {
        return static_cast<std::uint16_t>((word(0x380 + (index / 2) * 4) >> ((index & 1U) * 16U)) & 0x7fffU);
    }
};

} // namespace ravenemu::nds
