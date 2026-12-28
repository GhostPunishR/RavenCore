#include "services/file_session.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::n3ds {

namespace {

constexpr auto out_of_file = result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::fs, 0x2c1);
constexpr auto read_only = result::make(result::Level::usage, result::Summary::not_supported, result::Module::fs, 0x2c6);

} // namespace

void FileSession::handle(Request& request) {
    switch (request.command()) {
    case 0x801: {  // OpenSubFile
        const auto offset = request.wide(1);
        const auto size = request.wide(3);
        if (offset > file_.size() || size > file_.size() - offset) return request.reply(out_of_file);
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {std::make_shared<Session>(std::make_shared<FileSession>(file_.part(offset, size)))});
    }
    case 0x802: return read(request);  // Read
    case 0x803:                        // Write
    case 0x805:                        // SetSize
        return request.reply(read_only);
    case 0x804:  // GetSize
        request.reply(result::success, 3);
        return request.set_wide(2, file_.size());
    case 0x808:  // Close
    case 0x809:  // Flush
        return request.reply(result::success);
    case 0x80a:  // SetPriority
        priority_ = request.word(1);
        return request.reply(result::success);
    case 0x80b:  // GetPriority
        request.reply(result::success, 2);
        return request.set(2, priority_);
    case 0x80c:  // OpenLinkFile : le même fichier, par un autre lien
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {std::make_shared<Session>(std::make_shared<FileSession>(file_))});
    default: return request.unsupported("fichier");
    }
}

// Une lecture s'arrête à la fin du fichier ; elle rend les octets lus.
void FileSession::read(Request& request) {
    const auto offset = request.wide(1);
    const auto left = offset < file_.size() ? file_.size() - offset : 0;
    const auto size = static_cast<std::uint32_t>(std::min<std::uint64_t>(request.word(3), left));
    const auto address = request.word(5);
    if (!request.space().writable(address, size)) throw MemoryFault(address, Access::write);
    std::array<std::uint8_t, 0x4000> block{};
    for (std::uint32_t done = 0; done < size;) {
        const auto part = std::span{block}.first(std::min<std::size_t>(block.size(), size - done));
        file_.read(offset + done, part);
        request.space().write_bytes(address + done, part);
        done += static_cast<std::uint32_t>(part.size());
    }
    request.reply(result::success, 2, 2);
    request.set(2, size);
}

} // namespace ravenemu::n3ds
