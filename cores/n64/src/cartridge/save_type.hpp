#pragma once

#include "cartridge/rom.hpp"

#include <cstdint>

// La puce de sauvegarde d'une cartouche. Rien dans la ROM d'un jeu du commerce
// ne dit laquelle elle porte :
// - une SRAM et une FlashRAM se reconnaissent à la façon dont le jeu leur parle
//   (cartridge/save_memory.hpp) ;
// - une EEPROM annonce sa taille au jeu, et certains refusent la mauvaise : les
//   jeux à 16 Kbit sont dans une courte liste, les autres en ont 4.
// Un jeu amateur peut l'écrire dans son en-tête, selon la convention « ED ».
namespace ravenemu::n64 {

enum class SaveType : std::uint8_t { automatic, none, eeprom_4k, eeprom_16k, sram, flash };

// Rend `automatic` quand la puce se découvrira pendant le jeu.
[[nodiscard]] SaveType declared_save_type(const Rom& rom) noexcept;

} // namespace ravenemu::n64
