#pragma once

#include "cartridge/program.hpp"

// Contenu d'un titre : une partition d'une cartouche, ou un .cxi seul (GBATEK,
// « NCCH Format » et « NCCH Extended Header »).
namespace ravenemu::n3ds {

[[nodiscard]] bool is_ncch(const FileView& file);
// Contenu chiffré : EncryptedFileError.
[[nodiscard]] Program read_ncch(const FileView& file);

} // namespace ravenemu::n3ds
