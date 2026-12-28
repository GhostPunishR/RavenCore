#include "services/file_service.hpp"

#include "services/file_result.hpp"
#include "services/file_session.hpp"
#include "services/folder_session.hpp"
#include "services/path_argument.hpp"
#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

enum Flags : std::uint32_t { write_flag = 2, create_flag = 4 };

void reply_session(Request& request, std::shared_ptr<Service> service) {
    request.reply(result::success, 1, 2);
    request.set_handles(2, {std::make_shared<Session>(std::move(service))});
}

} // namespace

void FileService::handle(Request& request) {
    if (handle_entries(request) || handle_archives(request) || saves_.handle(request)) return;
    switch (request.command()) {
    case 0x801:  // Initialize
    case 0x861:  // InitializeWithSdkVersion
        return request.reply(result::success);
    case 0x813:  // GetCardType : une carte 3DS
    case 0x821:  // CardSlotIsInserted
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x817:  // IsSdmcDetected
    case 0x818:  // IsSdmcWritable
        request.reply(result::success, 2);
        return request.set(2, 1);
    case 0x82f:  // GetProgramLaunchInfo
        request.reply(result::success, 5);
        request.set_wide(2, program_id_);
        request.set(4, homebrew_ ? 1 : 2);
        return request.set(5, 0);
    case 0x862:  // SetPriority
        priority_ = request.word(1);
        return request.reply(result::success);
    case 0x863:  // GetPriority
        request.reply(result::success, 2);
        return request.set(2, priority_);
    case 0x868:  // GetMediaType : 1, carte SD ; 2, cartouche
        request.reply(result::success, 2);
        return request.set(2, homebrew_ ? 1 : 2);
    default: return request.unsupported("fs:USER");
    }
}

// Fichiers et dossiers d'une archive ouverte.
bool FileService::handle_entries(Request& request) {
    const auto command = request.command();
    const auto folder = command == 0x806 || command == 0x807 || command == 0x809 || command == 0x80a;
    switch (command) {
    case 0x803: open_directly(request); return true;           // OpenFileDirectly
    case 0x805: case 0x80a: rename(request, folder); return true;  // RenameFile, RenameDirectory
    case 0x80b: open_folder(request); return true;             // OpenDirectory
    case 0x802:                                                // OpenFile
    case 0x804: case 0x806: case 0x807:                        // DeleteFile, DeleteDirectory, avec son contenu ou non
    case 0x808: case 0x809: break;                             // CreateFile, CreateDirectory
    default: return false;
    }
    const auto* archive = archives_.find(request.wide(2));
    if (!archive) return request.reply(file_result::not_found), true;
    if (command == 0x802) return open_file(request, *archive, {request, 4, 9}, request.word(6)), true;

    const PathArgument argument{request, 4, command == 0x808 ? 10U : command == 0x809 ? 8U : 7U};
    const auto path = argument.path();
    if (!archive->tree) request.reply(file_result::not_permitted);
    else if (!path) request.reply(argument.error());
    else if (command == 0x808) request.reply(file_result::of(archive->tree->create_file(*path, request.wide(7))));
    else if (command == 0x809) request.reply(file_result::of(archive->tree->create_folder(*path)));
    else request.reply(file_result::of(archive->tree->remove(*path, folder, command == 0x807)));
    return true;
}

bool FileService::handle_archives(Request& request) {
    const auto command = request.command();
    switch (command) {
    case 0x80c: open_archive(request); return true;  // OpenArchive
    case 0x870: {                                    // CheckArchive
        Result status{};
        if (find_archive(request, request.word(1), {request, 2, 5}, status)) status = result::success;
        request.reply(status);
        return true;
    }
    case 0x80e:                                      // CloseArchive
        request.reply(archives_.close(request.wide(1)) ? result::success : file_result::not_found);
        return true;
    case 0x814: case 0x849: {  // GetSdmcArchiveResource, GetArchiveResource
        constexpr std::uint32_t cluster = 0x8000;
        request.reply(result::success, 5);
        request.set(2, FileTree::block_size);
        request.set(3, cluster);
        request.set(4, static_cast<std::uint32_t>(storage_->card().limits().bytes / cluster));
        request.set(5, static_cast<std::uint32_t>(storage_->card().free_bytes() / cluster));
        return true;
    }
    case 0x80d: case 0x812: case 0x85a: case 0x85b: case 0x875: case 0x876: break;
    default: return false;
    }
    auto* archive = archives_.find(request.wide(1));
    if (!archive) return request.reply(file_result::not_found), true;
    switch (command) {
    case 0x80d:  // ControlArchive : 0 valide la sauvegarde, gardée ici à chaque écriture
        if (request.word(3) == 0) request.reply(result::success, 1, 4);
        else request.unsupported("fs:USER");
        break;
    case 0x812:  // GetFreeBytes
        request.reply(result::success, 3);
        request.set_wide(2, archive->tree ? archive->tree->free_bytes() : 0);
        break;
    case 0x85a:  // SetArchivePriority
        archive->priority = request.word(3);
        request.reply(result::success);
        break;
    case 0x875:  // SetSaveArchiveSecureValue, GetSaveArchiveSecureValue : la seule sauvegarde est celle du programme
    case 0x876:
        if (archive->id != ArchiveId::save) request.reply(file_result::not_permitted);
        else if (command == 0x875) saves_.set_own_value(request, request.word(3), request.wide(4));
        else saves_.get_own_value(request, request.word(3));
        break;
    default:  // GetArchivePriority
        request.reply(result::success, 2);
        request.set(2, archive->priority);
        break;
    }
    return true;
}

std::optional<OpenArchive> FileService::find_archive(Request& request, std::uint32_t id, const PathArgument& path, Result& error) {
    error = file_result::not_found;
    const auto archive = static_cast<ArchiveId>(id);
    switch (archive) {
    case ArchiveId::program: return OpenArchive{archive, nullptr, 0};
    case ArchiveId::card: return OpenArchive{archive, storage_->shared_card(), 0};
    case ArchiveId::save:
        if (const auto* save = storage_->save()) return OpenArchive{archive, save->tree, 0};
        error = file_result::not_formatted;
        return std::nullopt;
    case ArchiveId::extra: {  // support, puis identifiant
        const auto low = path.word(1);
        const auto* area = low ? storage_->extra(std::uint64_t{*path.word(2)} << 32U | *low) : nullptr;
        if (!area) return std::nullopt;
        return OpenArchive{archive, area->tree, 0};
    }
    }
    request.kernel().log("fs:USER : archive absente, n° " + std::to_string(id));
    return std::nullopt;
}

void FileService::open_archive(Request& request) {
    Result error{};
    auto archive = find_archive(request, request.word(1), {request, 2, 5}, error);
    if (!archive) return request.reply(error);
    const auto number = archives_.open(std::move(*archive));
    if (number == 0) return request.reply(file_result::no_space);
    request.reply(result::success, 3);
    request.set_wide(2, number);
}

void FileService::open_file(Request& request, const OpenArchive& archive, const PathArgument& path, std::uint32_t flags) {
    if (!archive.tree) {  // chemin binaire : 0, le RomFS
        if (romfs_.empty() || path.word(0) != 0U) {
            request.kernel().log("fs:USER : fichier du programme absent");
            return request.reply(file_result::not_found);
        }
        return reply_session(request, std::make_shared<FileSession>(std::make_shared<GameFile>(romfs_)));
    }
    const auto where = path.path();
    if (!where) return request.reply(path.error());
    // La taille de données supplémentaires est fixée quand on les crée.
    const auto grow = archive.id != ArchiveId::extra;
    auto file = archive.tree->find(*where);
    if (!file && (flags & create_flag) != 0 && grow) {
        if (const auto status = archive.tree->create_file(*where, 0); status != FileTree::Status::done)
            return request.reply(file_result::of(status));
        file = archive.tree->find(*where);
    }
    if (!file) return request.reply(file_result::not_found);
    if (file->folder) return request.reply(file_result::wrong_kind);
    const StoredFile::Access access{(flags & write_flag) != 0, grow};
    reply_session(request, std::make_shared<FileSession>(std::make_shared<StoredFile>(archive.tree, std::move(file), access)));
}

void FileService::open_directly(Request& request) {
    Result error{};
    const auto archive = find_archive(request, request.word(2), {request, 3, 10}, error);
    if (!archive) return request.reply(error);
    open_file(request, *archive, {request, 5, 12}, request.word(7));
}

void FileService::open_folder(Request& request) {
    const auto* archive = archives_.find(request.wide(1));
    if (!archive || !archive->tree) return request.reply(file_result::not_found);
    const PathArgument argument{request, 3, 6};
    const auto path = argument.path();
    if (!path) return request.reply(argument.error());
    const auto folder = archive->tree->find(*path);
    if (!folder) return request.reply(file_result::not_found);
    if (!folder->folder) return request.reply(file_result::wrong_kind);
    reply_session(request, std::make_shared<FolderSession>(*folder));
}

void FileService::rename(Request& request, bool folder) {
    const auto* source = archives_.find(request.wide(2));
    const auto* target = archives_.find(request.wide(6));
    if (!source || !target) return request.reply(file_result::not_found);
    // Un déplacement ne change pas d'archive.
    if (!source->tree || source->tree != target->tree) return request.reply(file_result::not_permitted);
    const PathArgument from{request, 4, 11};
    const PathArgument to{request, 8, 13};
    const auto from_path = from.path();
    const auto to_path = to.path();
    if (!from_path || !to_path) return request.reply(from_path ? to.error() : from.error());
    const auto status = source->tree->move(*from_path, *to_path, folder);
    request.reply(status == FileTree::Status::already_exists ? file_result::target_exists : file_result::of(status));
}

} // namespace ravenemu::n3ds
