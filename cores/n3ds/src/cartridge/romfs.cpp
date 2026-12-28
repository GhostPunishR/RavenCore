#include "cartridge/romfs.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t magic = 0x4346'5649;   // « IVFC »
constexpr std::uint32_t version = 0x0001'0000;
constexpr std::uint32_t header_size = 0x60;    // de quoi l'aligner sur 0x20

} // namespace

bool is_romfs(const FileView& romfs) {
    if (romfs.size() < header_size) return false;
    const auto header = romfs.bytes(0, 8);
    return little_endian<std::uint32_t>(header, 0) == magic && little_endian<std::uint32_t>(header, 4) == version;
}

FileView romfs_files(const FileView& romfs) {
    if (!is_romfs(romfs)) throw FileError("Fichiers du jeu (RomFS) abîmés.");
    const auto header = romfs.bytes(0, header_size);
    const auto block = little_endian<std::uint32_t>(header, 0x4c);
    if (block < 9 || block > 24) throw FileError("Fichiers du jeu (RomFS) abîmés.");
    // Les sommes du premier niveau suivent l'en-tête ; les fichiers, au bloc d'après.
    const std::uint64_t mask = (std::uint64_t{1} << block) - 1U;
    const std::uint64_t begin = (std::uint64_t{header_size} + little_endian<std::uint32_t>(header, 8) + mask) & ~mask;
    return romfs.part(begin, little_endian<std::uint64_t>(header, 0x44));
}

} // namespace ravenemu::n3ds
