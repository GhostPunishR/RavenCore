#pragma once

#include "cartridge/save_data.hpp"

#include <cstdint>
#include <span>

// Le Controller Pak : 32 Kio de mémoire à pile dans une manette, rangés par le
// jeu en 128 pages de 256 octets.
namespace ravenemu::n64 {

// Prépare un Controller Pak vide, comme le ferait le jeu : sans cela, le premier
// qui l'ouvre le dit abîmé et propose de le réparer. `serial` distingue les
// Controller Paks entre eux.
void format_controller_pak(std::span<std::uint8_t, SaveData::pak_size> pak, std::uint8_t serial) noexcept;

} // namespace ravenemu::n64
