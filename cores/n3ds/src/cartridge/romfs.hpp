#pragma once

#include "cartridge/file_view.hpp"

// Fichiers du jeu (GBATEK, « NCCH RomFS »).
namespace ravenemu::n3ds {

[[nodiscard]] bool is_romfs(const FileView& romfs);
// Le niveau 3 : dossiers et fichiers, sans les sommes de contrôle qui les
// entourent. C'est ce que le système de la 3DS donne au jeu, qui le lit lui-même.
[[nodiscard]] FileView romfs_files(const FileView& romfs);

} // namespace ravenemu::n3ds
