#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

// Les fichiers que le joueur dépose dans le dossier système du frontend : boot
// ROM, BIOS, mémoire du 64DD. RavenCore n'en fournit aucun.
namespace ravenemu::libretro {

// Premier des fichiers du dossier système qui existe et a l'une des tailles
// attendues ; vide sinon. Un fichier d'une autre taille est ignoré, et le
// journal dit pourquoi, `what` en tête.
std::vector<std::uint8_t> read_system_file(std::initializer_list<const char*> files, std::initializer_list<std::size_t> sizes, const std::string& what);

} // namespace ravenemu::libretro
