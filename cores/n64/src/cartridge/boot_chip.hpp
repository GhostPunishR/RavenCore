#pragma once

#include <cstdint>
#include <span>

// Le circuit CIC de la cartouche. Il donne au démarrage une graine, dont le
// programme de démarrage de la cartouche se sert pour vérifier la ROM : chaque
// modèle de circuit va avec son programme. L'empreinte du programme suffit
// donc à reconnaître le circuit.
namespace ravenemu::n64 {

enum class BootChip : std::uint8_t { cic_6101, cic_6102, cic_6103, cic_6105, cic_6106 };

// `boot_code` : les octets 0x40 à 0xFFF de la ROM. Un programme inconnu (jeu
// amateur) prend le circuit le plus courant, le 6102.
[[nodiscard]] BootChip identify_boot_chip(std::span<const std::uint8_t> boot_code) noexcept;

[[nodiscard]] constexpr std::uint8_t boot_seed(BootChip chip) noexcept {
    switch (chip) {
    case BootChip::cic_6103: return 0x78;
    case BootChip::cic_6105: return 0x91;
    case BootChip::cic_6106: return 0x85;
    default: return 0x3F;
    }
}

} // namespace ravenemu::n64
