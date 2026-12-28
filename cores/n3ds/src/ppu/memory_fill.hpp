#pragma once

#include <cstdint>
#include <span>

// Remplissage d'une mémoire par un motif de deux, trois ou quatre octets (GBATEK,
// « GPU_MEMFILL_CNT »). Les bits 8 et 9 de `control` donnent sa largeur.
namespace ravenemu::n3ds {

void fill_memory(std::span<std::uint8_t> memory, std::uint32_t value, std::uint32_t control) noexcept;

} // namespace ravenemu::n3ds
