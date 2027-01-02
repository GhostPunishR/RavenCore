#include "services/save_commands.hpp"

#include "services/archive.hpp"
#include "services/file_result.hpp"
#include "services/path_argument.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

// Description de données supplémentaires : support, puis identifiant au deuxième mot.
std::uint64_t extra_id(const Request& request) { return request.wide(2); }

} // namespace

const SaveArea* SaveCommands::find_extra(const Request& request) const { return storage_->extra(extra_id(request)); }

bool SaveCommands::handle(Request& request) {
    switch (request.command()) {
    case 0x80f: format_own_save(request); return true;             // FormatThisUserSaveData
    case 0x830: create_extra_without_limit(request); return true;  // CreateExtSaveData, avant 3.0
    case 0x83d:  // CheckAuthorityToAccessExtSaveData
        request.reply(result::success, 2);
        request.set(2, 1);
        return true;
    case 0x845: describe(request); return true;       // GetFormatInfo
    case 0x84c: format_save(request); return true;    // FormatSaveData
    case 0x851: create_extra(request); return true;   // CreateExtSaveData
    case 0x835:                                       // DeleteExtSaveData, avant 3.0 : la fin de l'identifiant
    case 0x852:                                       // DeleteExtSaveData
        request.reply(storage_->remove_extra(request.command() == 0x835 ? request.word(2) : extra_id(request)) ? result::success
                                                                                                               : file_result::not_found);
        return true;
    // ReadExtSaveDataIcon, puis sa forme d'avant 3.0
    case 0x853: read_icon(request, {request.word(7), request.word(5)}); return true;
    case 0x832: read_icon(request, {request.word(6), request.word(4)}); return true;
    case 0x83f:                                          // GetExtDataBlockSize, avant 3.0
    case 0x854: measure_extra(request); return true;     // GetExtDataBlockSize
    case 0x855: list_extra(request); return true;        // EnumerateExtSaveData
    case 0x865: set_secure_value(request); return true;  // SetSaveDataSecureValue
    case 0x866: get_secure_value(request); return true;  // GetSaveDataSecureValue
    case 0x86e: set_own_value(request, request.word(1), request.wide(2)); return true;  // SetThisSaveDataSecureValue
    case 0x86f: get_own_value(request, request.word(1)); return true;                   // GetThisSaveDataSecureValue
    default: return false;
    }
}

// Sa taille est celle que le programme annonce. Le mot 4 est celle d'un bloc, que les
// jeux laissent à 0x200 (3dbrew, « FS:FormatSaveData »), et non leur nombre.
void SaveCommands::prepare_save(const SaveArea::Format& format) {
    storage_->set_save(Storage::make_area(format, save_size_ != 0 ? save_size_ : Storage::area_limits.bytes));
}

void SaveCommands::format_save(Request& request) {
    if (static_cast<ArchiveId>(request.word(1)) != ArchiveId::save) return request.reply(file_result::not_found);
    prepare_save({request.word(5), request.word(6), (request.word(9) & 0xffU) != 0});
    request.reply(result::success);
}

// La première façon de la préparer.
void SaveCommands::format_own_save(Request& request) {
    prepare_save({request.word(2), request.word(3), (request.word(6) & 0xffU) != 0});
    request.reply(result::success);
}

void SaveCommands::describe(Request& request) {
    const SaveArea* area = nullptr;
    const auto archive = static_cast<ArchiveId>(request.word(1));
    if (archive == ArchiveId::save) {
        area = storage_->save();
        if (!area) return request.reply(file_result::not_formatted);
    } else if (archive == ArchiveId::extra) {
        const PathArgument path{request, 2, 5};
        const auto low = path.word(1);
        if (low) area = storage_->extra(std::uint64_t{*path.word(2)} << 32U | *low);
    }
    if (!area) return request.reply(file_result::not_found);
    request.reply(result::success, 5);
    request.set(2, static_cast<std::uint32_t>(area->tree->limits().bytes));
    request.set(3, area->format.folders);
    request.set(4, area->format.files);
    request.set(5, area->format.duplicated);
}

Result SaveCommands::add_extra(Request& request, const SaveArea::Format& format, std::uint64_t size, Request::Buffer icon) {
    const auto id = extra_id(request);
    if (storage_->extra(id)) return file_result::already_exists;
    if (icon.size > Storage::maximum_icon) return file_result::no_space;
    auto area = Storage::make_area(format, size);
    area.icon = request.read(icon.address, icon.size);
    return storage_->add_extra(id, std::move(area)) ? result::success : file_result::no_space;
}

void SaveCommands::create_extra(Request& request) {
    request.reply(add_extra(request, {request.word(5), request.word(6), false}, request.wide(7), {request.word(11), request.word(9)}), 1, 2);
}

void SaveCommands::create_extra_without_limit(Request& request) {
    constexpr auto no_limit = ~std::uint64_t{0};
    request.reply(add_extra(request, {request.word(5), request.word(6), false}, no_limit, {request.word(8), request.word(4)}), 1, 2);
}

void SaveCommands::read_icon(Request& request, Request::Buffer buffer) {
    const auto* area = find_extra(request);
    if (!area) return request.reply(file_result::not_found);
    const auto size = request.write(buffer, area->icon);
    request.reply(result::success, 2, 2);
    request.set(2, size);
}

void SaveCommands::measure_extra(Request& request) {
    const auto* area = find_extra(request);
    if (!area) return request.reply(file_result::not_found);
    request.reply(result::success, 6);
    request.set_wide(2, area->tree->limits().bytes / FileTree::block_size);
    request.set_wide(4, area->tree->free_bytes() / FileTree::block_size);
    request.set(6, FileTree::block_size);
}

// Identifiants, sur quatre ou huit octets, autant que le tampon en tient.
void SaveCommands::list_extra(Request& request) {
    const auto size = request.word(1);
    const auto width = request.word(3);
    const auto address = request.word(6);
    if (width != 4 && width != 8) return request.reply(file_result::bad_path);
    std::uint32_t count = 0;
    for (const auto& [id, area] : storage_->extra_areas()) {
        if (count == size / width) break;
        if (width == 4) request.space().write(address + count * width, static_cast<std::uint32_t>(id));
        else request.space().write(address + count * width, id);
        ++count;
    }
    request.reply(result::success, 2, 2);
    request.set(2, count);
}

void SaveCommands::set_secure_value(Request& request) {
    const Storage::SecureSlot slot{request.word(3), request.word(4) << 8U | (request.word(5) & 0xffU)};
    request.reply(storage_->set_secure_value(slot, request.wide(1)) ? result::success : file_result::no_space);
}

void SaveCommands::set_own_value(Request& request, std::uint32_t slot, std::uint64_t value) {
    request.reply(storage_->set_secure_value({slot, title_}, value) ? result::success : file_result::no_space);
}

void SaveCommands::get_own_value(Request& request, std::uint32_t slot) const {
    const auto value = storage_->secure_value({slot, title_});
    request.reply(result::success, 5);
    request.set(2, value.has_value());
    request.set(3, on_card_);
    request.set_wide(4, value.value_or(0));
}

void SaveCommands::get_secure_value(Request& request) {
    const auto value = storage_->secure_value({request.word(1), request.word(2) << 8U | (request.word(3) & 0xffU)});
    request.reply(result::success, 4);
    request.set(2, value.has_value());
    request.set_wide(3, value.value_or(0));
}

} // namespace ravenemu::n3ds
