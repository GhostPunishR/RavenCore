#include "services/file_service.hpp"

#include "services/file_session.hpp"
#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t program_files = 3;  // archive du programme lancé
constexpr auto not_found = result::make(result::Level::status, result::Summary::not_found, result::Module::fs, 120);

} // namespace

void FileService::handle(Request& request) {
    switch (request.command()) {
    case 0x801:  // Initialize
    case 0x861:  // InitializeWithSdkVersion
    case 0x80e:  // CloseArchive
        return request.reply(result::success);
    case 0x803: return open_program_file(request);  // OpenFileDirectly
    case 0x80c:                                     // OpenArchive
        request.kernel().log("fs:USER : archive absente, n° " + std::to_string(request.word(1)));
        return request.reply(not_found);
    case 0x817:  // IsSdmcDetected
    case 0x818:  // IsSdmcWritable
    case 0x821:  // CardSlotIsInserted
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x862:  // SetPriority
        priority_ = request.word(1);
        return request.reply(result::success);
    case 0x863:  // GetPriority
        request.reply(result::success, 2);
        return request.set(2, priority_);
    default: return request.unsupported("fs:USER");
    }
}

// Chemin binaire de douze octets : 0 pour le RomFS, suivi de zéros.
void FileService::open_program_file(Request& request) {
    constexpr std::uint32_t binary_path = 2;
    const auto path_size = request.word(6);
    if (request.word(2) != program_files || request.word(5) != binary_path || path_size != 12 || romfs_.empty() ||
        little_endian<std::uint32_t>(request.read(request.word(12), path_size), 0) != 0) {
        request.kernel().log("fs:USER : fichier absent, archive n° " + std::to_string(request.word(2)));
        return request.reply(not_found);
    }
    request.reply(result::success, 1, 2);
    request.set_handles(2, {std::make_shared<Session>(std::make_shared<FileSession>(romfs_))});
}

} // namespace ravenemu::n3ds
