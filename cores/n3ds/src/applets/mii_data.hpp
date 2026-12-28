#pragma once

#include <cstdint>
#include <span>
#include <vector>

// Le Mii du propriétaire de la console, dans la forme que les jeux se transmettent
// (CFLStoreData de libctru, mii.h).
namespace ravenemu::n3ds {

// Les 0x5C octets du Mii, deux octets nuls et sa somme de contrôle.
[[nodiscard]] std::vector<std::uint8_t> owner_mii();

// CRC-16 de polynôme 0x1021, parti de zéro ; rangé poids fort en tête, il annule celui
// de l'ensemble.
[[nodiscard]] std::uint16_t mii_checksum(std::span<const std::uint8_t> bytes) noexcept;

} // namespace ravenemu::n3ds
