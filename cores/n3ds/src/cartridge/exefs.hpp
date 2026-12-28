#pragma once

#include "cartridge/file_view.hpp"

#include <string_view>

// Fichiers du programme : .code, icon, banner, logo (GBATEK, « NCCH ExeFS »).
namespace ravenemu::n3ds {

// Vrai si les dix en-têtes de fichiers ont un sens : faux pour un ExeFS chiffré.
[[nodiscard]] bool is_plausible_exefs(const FileView& exefs);
// Fichier de ce nom, ou une vue vide.
[[nodiscard]] FileView exefs_file(const FileView& exefs, std::string_view name);

} // namespace ravenemu::n3ds
