#include "cartridge/exefs.hpp"

#include <algorithm>
#include <string>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t header_size = 0x200;
constexpr std::size_t file_count = 10;
constexpr std::size_t entry_size = 0x10;
constexpr std::size_t name_size = 8;

} // namespace

bool is_plausible_exefs(const FileView& exefs) {
    const auto header = exefs.bytes(0, header_size);
    bool found = false;
    for (std::size_t index = 0; index < file_count; ++index) {
        const auto entry = std::span{header}.subspan(index * entry_size, entry_size);
        const auto name = entry.first(name_size);
        const auto end = std::ranges::find(name, std::uint8_t{0});
        if (!std::all_of(name.begin(), end, [](std::uint8_t c) { return c > 0x20 && c < 0x7f; }) ||
            !std::all_of(end, name.end(), [](std::uint8_t c) { return c == 0; }))
            return false;
        const std::uint64_t offset = little_endian<std::uint32_t>(entry, 8);
        const std::uint64_t size = little_endian<std::uint32_t>(entry, 12);
        if (header_size + offset + size > exefs.size()) return false;
        found |= end != name.begin();
    }
    return found;
}

FileView exefs_file(const FileView& exefs, std::string_view name) {
    const auto header = exefs.bytes(0, header_size);
    for (std::size_t index = 0; index < file_count; ++index) {
        const auto entry = std::span{header}.subspan(index * entry_size, entry_size);
        std::string found;
        for (std::size_t position = 0; position < name_size && entry[position] != 0; ++position)
            found += static_cast<char>(entry[position]);
        if (found == name)
            return exefs.part(std::uint64_t{header_size} + little_endian<std::uint32_t>(entry, 8),
                              little_endian<std::uint32_t>(entry, 12));
    }
    return {};
}

} // namespace ravenemu::n3ds
