#pragma once

#include <cstdint>
#include <vector>

// Fichier .code compressé d'un jeu (GBATEK, « LZrev - Reverse Decompression »).
namespace ravenemu::n3ds {

// `size_limit` borne la taille décompressée. Fichier abîmé : FileError.
[[nodiscard]] std::vector<std::uint8_t> decompress_code(std::vector<std::uint8_t> code, std::size_t size_limit);

} // namespace ravenemu::n3ds
