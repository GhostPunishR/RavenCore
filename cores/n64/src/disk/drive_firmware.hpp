#pragma once

#include "cartridge/rom.hpp"
#include "disk/disk.hpp"

#include <cstdint>
#include <memory>

// La mémoire morte du lecteur 64DD (0x06000000) : son programme de démarrage,
// une police de caractères et des sons, que certains jeux y prennent. Elle
// appartient à Nintendo : c'est au joueur de fournir la sienne. Elle a la forme
// d'une cartouche.
namespace ravenemu::n64 {

inline constexpr std::uint32_t firmware_base = 0x06000000;
inline constexpr std::uint32_t firmware_end = 0x06400000;

// La mémoire de ce lecteur va avec ce disque : un jeu attend celle de sa région
// et s'arrête sans fin devant une autre.
[[nodiscard]] bool firmware_fits(const Rom& firmware, DiskRegion region) noexcept;

// À défaut, une mémoire vide où les jeux trouvent ce qu'ils vérifient, sans les
// caractères ni les sons.
[[nodiscard]] std::shared_ptr<const Rom> blank_firmware(DiskRegion region);

// La graine que donne le circuit de sécurité du lecteur (cartridge/boot_chip.hpp).
[[nodiscard]] std::uint8_t firmware_seed(const Rom& firmware) noexcept;

} // namespace ravenemu::n64
