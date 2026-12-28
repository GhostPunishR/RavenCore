#include "services/save_commands.hpp"

#include "services/archive.hpp"
#include "services/file_result.hpp"
#include "services/path_argument.hpp"
#include "services/request.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

// Description de données supplémentaires : support, puis identifiant au deuxième mot.
std::uint64_t extra_id(const Request& request) { return request.wide(2); }

} // namespace

SaveArea* SaveCommands::find_extra(const Request& request) {
    const auto found = storage_->extra.find(extra_id(request));
    return found == storage_->extra.end() ? nullptr : &found->second;
}

bool SaveCommands::handle(Request& request) {
    switch (request.command()) {
    case 0x83d:  // CheckAuthorityToAccessExtSaveData
        request.reply(result::success, 2);
        request.set(2, 1);
        return true;
    case 0x845: describe(request); return true;       // GetFormatInfo
    case 0x84c: format_save(request); return true;    // FormatSaveData
    case 0x851: create_extra(request); return true;   // CreateExtSaveData
    case 0x852:                                       // DeleteExtSaveData
        request.reply(storage_->extra.erase(extra_id(request)) != 0 ? result::success : file_result::not_found);
        return true;
    case 0x853: read_icon(request); return true;         // ReadExtSaveDataIcon
    case 0x854: measure_extra(request); return true;     // GetExtDataBlockSize
    case 0x855: list_extra(request); return true;        // EnumerateExtSaveData
    case 0x865: set_secure_value(request); return true;  // SetSaveDataSecureValue
    case 0x866: get_secure_value(request); return true;  // GetSaveDataSecureValue
    default: return false;
    }
}

void SaveCommands::format_save(Request& request) {
    if (static_cast<ArchiveId>(request.word(1)) != ArchiveId::save) return request.reply(file_result::not_found);
    const SaveArea::Format format{request.word(5), request.word(6), (request.word(9) & 0xffU) != 0};
    storage_->save = std::make_unique<SaveArea>(Storage::make_area(format, std::uint64_t{request.word(4)} * FileTree::block_size));
    request.reply(result::success);
}

void SaveCommands::describe(Request& request) {
    const SaveArea* area = nullptr;
    const auto archive = static_cast<ArchiveId>(request.word(1));
    if (archive == ArchiveId::save) {
        area = storage_->save.get();
        if (!area) return request.reply(file_result::not_formatted);
    } else if (archive == ArchiveId::extra) {
        const PathArgument path{request, 2, 5};
        const auto low = path.word(1);
        const auto found = low ? storage_->extra.find(std::uint64_t{*path.word(2)} << 32U | *low) : storage_->extra.end();
        if (found != storage_->extra.end()) area = &found->second;
    }
    if (!area) return request.reply(file_result::not_found);
    request.reply(result::success, 5);
    request.set(2, static_cast<std::uint32_t>(area->tree->limits().bytes));
    request.set(3, area->format.folders);
    request.set(4, area->format.files);
    request.set(5, area->format.duplicated);
}

void SaveCommands::create_extra(Request& request) {
    const auto id = extra_id(request);
    const auto icon_size = request.word(9);
    if (storage_->extra.contains(id)) return request.reply(file_result::already_exists);
    if (storage_->extra.size() == Storage::maximum_extra_areas || icon_size > Storage::maximum_icon)
        return request.reply(file_result::no_space);
    auto icon = request.read(request.word(11), icon_size);
    auto area = Storage::make_area({request.word(5), request.word(6), false}, request.wide(7));
    area.icon = std::move(icon);
    storage_->extra.emplace(id, std::move(area));
    request.reply(result::success, 1, 2);
}

void SaveCommands::read_icon(Request& request) {
    const auto* area = find_extra(request);
    if (!area) return request.reply(file_result::not_found);
    const auto size = request.write({request.word(7), request.word(5)}, area->icon);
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
    for (const auto& [id, area] : storage_->extra) {
        if (count == size / width) break;
        if (width == 4) request.space().write(address + count * width, static_cast<std::uint32_t>(id));
        else request.space().write(address + count * width, id);
        ++count;
    }
    request.reply(result::success, 2, 2);
    request.set(2, count);
}

void SaveCommands::set_secure_value(Request& request) {
    auto& values = storage_->secure_values;
    const std::pair slot{request.word(3), request.word(4) << 8U | (request.word(5) & 0xffU)};
    if (!values.contains(slot) && values.size() == Storage::maximum_secure_values) return request.reply(file_result::no_space);
    values[slot] = request.wide(1);
    request.reply(result::success);
}

void SaveCommands::get_secure_value(Request& request) {
    const auto& values = storage_->secure_values;
    const auto found = values.find({request.word(1), request.word(2) << 8U | (request.word(3) & 0xffU)});
    request.reply(result::success, 4);
    request.set(2, found != values.end());
    request.set_wide(3, found != values.end() ? found->second : 0);
}

} // namespace ravenemu::n3ds
