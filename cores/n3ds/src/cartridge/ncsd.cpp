#include "cartridge/ncsd.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t magic = 0x4453'434e;  // « NCSD »
constexpr std::uint32_t header_size = 0x200;

} // namespace

bool is_ncsd(const FileView& file) {
    return file.size() >= header_size && little_endian<std::uint32_t>(file.bytes(0x100, 4), 0) == magic;
}

FileView ncsd_game(const FileView& file) {
    const auto header = file.bytes(0, header_size);
    if (header[0x18e] > 8) throw FileError("Image de cartouche 3DS abîmée.");
    const auto unit = std::uint64_t{0x200} << header[0x18e];
    return file.part(little_endian<std::uint32_t>(header, 0x120) * unit, little_endian<std::uint32_t>(header, 0x124) * unit);
}

} // namespace ravenemu::n3ds
