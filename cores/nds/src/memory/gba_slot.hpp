#pragma once

#include "memory/memory_timing.hpp"

#include <cstdint>

// Lecture du slot GBA vide, la même pour les deux CPU ; chacun sait s'il en
// est le propriétaire (EXMEMCNT bit 7).
namespace ravenemu::nds {

// Slot GBA vide (GBATEK, « DS Memory Control - Cartridges and Main RAM ») :
// la ROM rend l'adresse / 2 par demi-mot, la RAM des 0xFF ; le CPU qui n'a pas
// le slot lit des 0.
inline std::uint32_t empty_gba_slot(std::uint32_t address, unsigned width, Region region, bool owner) noexcept {
    if (!owner) return 0;
    if (region == Region::gba_ram) return width == 4 ? 0xffff'ffffU : (1U << (8U * width)) - 1U;
    const auto half = [](std::uint32_t at) { return (at >> 1U) & 0xffffU; };
    const auto aligned = address & ~1U;
    if (width == 4) return half(aligned) | (half(aligned + 2) << 16U);
    const auto value = half(aligned);
    return width == 2 ? value : (value >> ((address & 1U) * 8U)) & 0xffU;
}

} // namespace ravenemu::nds
