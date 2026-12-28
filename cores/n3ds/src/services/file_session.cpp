#include "services/file_session.hpp"

#include "services/file_result.hpp"
#include "services/request.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::n3ds {

// Le fichier peut avoir rapetissé depuis l'ouverture de la partie.
std::uint64_t FileSession::size() const noexcept {
    const auto whole = file_->size();
    return part_ ? std::min(part_->size, whole - std::min(whole, part_->begin)) : whole;
}

void FileSession::handle(Request& request) {
    switch (request.command()) {
    case 0x801: return open_part(request);  // OpenSubFile
    case 0x802: return read(request);       // Read
    case 0x803: return write(request);      // Write
    case 0x804:                             // GetSize
        request.reply(result::success, 3);
        return request.set_wide(2, size());
    case 0x805:  // SetSize
        if (part_ || !file_->can_write()) return request.reply(file_result::not_permitted);
        return request.reply(file_result::of(file_->resize(request.wide(1))));
    case 0x806:  // GetAttributes : aucun n'est gardé
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x808:  // Close
    case 0x809:  // Flush : chaque écriture est déjà faite
        return request.reply(result::success);
    case 0x80a:  // SetPriority
        priority_ = request.word(1);
        return request.reply(result::success);
    case 0x80b:  // GetPriority
        request.reply(result::success, 2);
        return request.set(2, priority_);
    case 0x80c:  // OpenLinkFile : le même fichier, par un autre lien
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {std::make_shared<Session>(std::make_shared<FileSession>(file_, part_))});
    default: return request.unsupported("fichier");
    }
}

void FileSession::open_part(Request& request) {
    const auto offset = request.wide(1);
    const auto length = request.wide(3);
    if (offset > size() || length > size() - offset) return request.reply(file_result::out_of_file);
    request.reply(result::success, 1, 2);
    request.set_handles(2, {std::make_shared<Session>(std::make_shared<FileSession>(file_, Part{begin() + offset, length}))});
}

// Une lecture s'arrête à la fin du fichier ; elle rend les octets lus.
void FileSession::read(Request& request) {
    const auto offset = request.wide(1);
    const auto left = offset < size() ? size() - offset : 0;
    const auto length = static_cast<std::uint32_t>(std::min<std::uint64_t>(request.word(3), left));
    const auto address = request.word(5);
    if (!request.space().writable(address, length)) throw MemoryFault(address, Access::write);
    std::array<std::uint8_t, 0x4000> block{};
    for (std::uint32_t done = 0; done < length;) {
        const auto part = std::span{block}.first(std::min<std::size_t>(block.size(), length - done));
        file_->read(begin() + offset + done, part);
        request.space().write_bytes(address + done, part);
        done += static_cast<std::uint32_t>(part.size());
    }
    request.reply(result::success, 2, 2);
    request.set(2, length);
}

void FileSession::write(Request& request) {
    if (part_ || !file_->can_write()) return request.reply(file_result::not_permitted);
    const auto length = request.word(3);
    const auto address = request.word(6);
    if (!request.space().readable(address, length)) throw MemoryFault(address, Access::read);
    const auto output = file_->writable(request.wide(1), length);
    if (output) request.space().read_bytes(address, *output);
    request.reply(output ? result::success : file_result::no_space, 2, 2);
    request.set(2, output ? length : 0);
}

} // namespace ravenemu::n3ds
