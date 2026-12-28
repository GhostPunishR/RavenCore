#pragma once

#include "memory/physical_memory.hpp"

#include <cstdint>

// Copies d'image faites par le processeur graphique (GBATEK, « Memory Copy ») : du
// tampon de dessin vers l'écran, avec changement d'ordre, de format et de taille, ou
// d'une zone de mémoire à une autre par lignes. Les adresses sont physiques.
namespace ravenemu::n3ds {

struct ImageTransfer {
    std::uint32_t source{};
    std::uint32_t destination{};
    std::uint32_t size{};         // largeur et hauteur avant réduction, sur 16 bits chacune
    std::uint32_t source_size{};  // largeur d'une ligne de la source, si elle dépasse l'image
    std::uint32_t flags{};
};
struct TextureCopy {
    std::uint32_t source{};
    std::uint32_t destination{};
    std::uint32_t size{};              // octets copiés en tout
    std::uint32_t source_line{};       // largeur et saut d'une ligne, par 16 octets, sur 16 bits chacun
    std::uint32_t destination_line{};
};

// Renvoient faux, sans rien écrire, quand la demande sort de la mémoire ou n'a pas de
// sens pour le matériel.
[[nodiscard]] bool transfer_image(PhysicalMemory& memory, const ImageTransfer& transfer);
[[nodiscard]] bool copy_texture(PhysicalMemory& memory, const TextureCopy& copy);

} // namespace ravenemu::n3ds
