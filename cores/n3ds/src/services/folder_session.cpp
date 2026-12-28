#include "services/folder_session.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <span>

namespace ravenemu::n3ds {

namespace {

constexpr std::size_t entry_size = 0x228;
using Entry = std::array<std::uint8_t, entry_size>;

template <class T>
void put(Entry& entry, std::size_t offset, T value) {
    for (std::size_t index = 0; index < sizeof(T); ++index) entry[offset + index] = static_cast<std::uint8_t>(value >> (8U * index));
}

// Nom court à l'ancienne : lettres et chiffres en capitales, sur `size` places.
void put_short(Entry& entry, std::size_t offset, std::size_t size, std::u16string_view text) {
    std::size_t place = 0;
    for (const auto character : text) {
        if (place == size) return;
        const auto lower = character >= u'a' && character <= u'z';
        if (lower || (character >= u'A' && character <= u'Z') || (character >= u'0' && character <= u'9') || character == u'_')
            entry[offset + place++] = static_cast<std::uint8_t>(lower ? character - u'a' + u'A' : character);
    }
}

Entry describe(const std::u16string& name, const FileNode& node) {
    constexpr std::uint32_t folder_attribute = 1;
    constexpr std::uint32_t archive_attribute = 1U << 16U;
    Entry entry{};
    for (std::size_t index = 0; index < name.size(); ++index) put(entry, index * 2U, static_cast<std::uint16_t>(name[index]));
    const auto dot = node.folder ? std::u16string::npos : name.rfind(u'.');
    put_short(entry, 0x20c, 8, std::u16string_view{name}.substr(0, dot));
    if (dot != std::u16string::npos) put_short(entry, 0x216, 3, std::u16string_view{name}.substr(dot + 1U));
    entry[0x21a] = 1;
    put(entry, 0x21c, node.folder ? folder_attribute : archive_attribute);
    put(entry, 0x220, std::uint64_t{node.bytes.size()});
    return entry;
}

} // namespace

void FolderSession::handle(Request& request) {
    switch (request.command()) {
    case 0x801: return read(request);  // Read
    case 0x802:                        // Close
        return request.reply(result::success);
    case 0x803:  // SetPriority
        priority_ = request.word(1);
        return request.reply(result::success);
    case 0x804:  // GetPriority
        request.reply(result::success, 2);
        return request.set(2, priority_);
    default: return request.unsupported("dossier");
    }
}

void FolderSession::read(Request& request) {
    const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(request.word(1), entries_.size() - next_));
    const auto address = request.word(3);
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto& [name, node] = entries_[next_++];
        request.space().write_bytes(address + index * static_cast<std::uint32_t>(entry_size), describe(name, *node));
    }
    request.reply(result::success, 2, 2);
    request.set(2, count);
}

} // namespace ravenemu::n3ds
