#pragma once

#include "cartridge/file_view.hpp"
#include "memory/page.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Un programme prêt à être placé en mémoire, quel que soit son fichier.
namespace ravenemu::n3ds {

// Le code d'un programme vit entre ces deux adresses virtuelles.
inline constexpr std::uint32_t code_area_begin = 0x0010'0000;
inline constexpr std::uint32_t code_area_end = 0x0400'0000;

struct Segment {
    std::uint32_t address{};           // début d'une page
    std::uint32_t size{};              // en mémoire, en pages entières
    std::vector<std::uint8_t> bytes;   // au plus `size` ; le reste est à zéro
};

struct Program {
    std::string title;                // nom interne, en ASCII
    std::uint64_t id{};               // identifiant du titre, 0 pour un homebrew
    Segment code;                     // lecture et exécution ; son début est le point d'entrée
    Segment read_only;                // lecture
    Segment data;                     // lecture et écriture, BSS comprise
    std::uint32_t stack_size{};
    std::uint32_t application_memory{};  // mémoire réservée aux applications
    std::uint32_t save_size{};        // de sa sauvegarde, 0 si elle n'est pas annoncée
    bool old_linear_memory{};         // écrit pour un système d'avant 8.0, dont la mémoire linéaire est ailleurs
    std::uint8_t priority{};          // du fil principal, 0 (urgent) à 63
    bool homebrew{};                  // .3dsx : lit ses fichiers dans son propre .3dsx
    FileView romfs;                   // fichiers du jeu, sans leurs sommes de contrôle ; vide s'il n'en a pas
    FileView icon;                    // titre et icône (SMDH) ; vide s'il n'en a pas
    std::array<std::uint8_t, 32> fingerprint{};  // de tout ce qui précède : un état instantané n'est qu'à ce programme
};

// Reconnaît le format au contenu : .3dsx, .3ds/.cci (NCSD) ou .cxi (NCCH).
[[nodiscard]] Program read_program(const FileView& file);

} // namespace ravenemu::n3ds
