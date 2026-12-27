#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// La mémoire centrale, telle que RetroAchievements la lit. Ses succès N64 ont
// été écrits sur des cœurs qui gardent la RDRAM par mots de 32 bits dans l'ordre
// des PC : l'octet A y est l'octet A ^ 3 de la console. RavenCore garde l'ordre de
// la console ; le frontend lit donc une copie retournée, refaite à chaque
// trame, à la même adresse jusqu'au déchargement du jeu. Écrire dans cette copie
// ne change rien au jeu.
namespace ravenemu::libretro {

class N64AchievementMemory {
public:
    // Donne la copie au frontend, à l'adresse 0x80000000 de la console.
    void declare(std::span<const std::uint8_t> ram);
    void refresh(std::span<const std::uint8_t> ram) noexcept;

private:
    std::vector<std::uint32_t> copy_;
};

} // namespace ravenemu::libretro
