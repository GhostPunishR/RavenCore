#pragma once

#include "memory/rdram.hpp"

#include <cstdint>
#include <vector>

// La mémoire centrale, telle que RetroAchievements la lit. Ses succès N64 ont
// été écrits sur des cœurs qui gardent la RDRAM par mots de 32 bits dans l'ordre
// des PC : l'octet A y est l'octet A ^ 3 de la console. RavenCore garde l'ordre de
// la console ; le frontend lit donc une copie retournée, mise à jour à chaque
// trame, à la même adresse jusqu'au déchargement du jeu. Seuls les blocs changés
// sont recopiés ; ceux où le RDP dessine encore le sont à la trame suivante.
// Écrire dans cette copie ne change rien au jeu.
namespace ravenemu::libretro {

class N64AchievementMemory {
public:
    // Donne la copie au frontend, à l'adresse 0x80000000 de la console.
    void declare(n64::Rdram& ram);
    void refresh(n64::Rdram& ram) noexcept;

private:
    std::vector<std::uint32_t> copy_;
};

} // namespace ravenemu::libretro
