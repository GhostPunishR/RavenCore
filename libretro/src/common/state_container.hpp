#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// États instantanés des cœurs Libretro de RavenCore : « RVL », le nombre de
// consoles en chiffre ('1' pour un jeu seul, '2' pour deux reliés par le câble
// link), puis l'état de chaque console derrière sa longueur (32 bits,
// petit-boutiste). Le reste du tampon, de taille fixe, vaut zéro.
namespace ravenemu::libretro {

class StatePacker {
public:
    // Vide les `capacity` octets de `out` et écrit l'en-tête pour `count` consoles.
    StatePacker(std::uint8_t* out, std::size_t capacity, std::size_t count) noexcept;
    // Ajoute l'état de la console suivante ; false s'il ne tient pas.
    bool add(std::span<const std::uint8_t> state) noexcept;

private:
    std::uint8_t* out_;
    std::size_t capacity_;
    std::size_t offset_ = 4;
};

// Les états d'un paquet de `count` consoles, dans le tampon ; nullopt s'il
// n'en est pas un, ou s'il est tronqué.
std::optional<std::vector<std::span<const std::uint8_t>>> unpack_states(const std::uint8_t* bytes, std::size_t size,
                                                                        std::size_t count);

} // namespace ravenemu::libretro
