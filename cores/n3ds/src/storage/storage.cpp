#include "storage/storage.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t signature = 0x5256'3344;  // « RV3D »
constexpr std::uint32_t version = 1;

void save_area(const SaveArea& area, detail::BinaryWriter& writer) {
    writer.u32(area.format.folders);
    writer.u32(area.format.files);
    writer.boolean(area.format.duplicated);
    writer.u32(static_cast<std::uint32_t>(area.icon.size()));
    writer.raw(area.icon);
    area.tree->save(writer);
}

SaveArea load_area(detail::BinaryReader& reader) {
    SaveArea area;
    area.format.folders = reader.u32();
    area.format.files = reader.u32();
    area.format.duplicated = reader.boolean();
    const auto icon = reader.view(reader.u32());
    if (icon.size() > Storage::maximum_icon) throw SaveStateError("Sauvegarde 3DS : icône trop grande");
    area.icon.assign(icon.begin(), icon.end());
    area.tree = std::make_shared<FileTree>(Storage::area_limits);
    area.tree->load(reader);
    return area;
}

} // namespace

SaveArea Storage::make_area(const SaveArea::Format& format, std::uint64_t bytes) {
    const auto entries = std::min<std::uint64_t>(std::uint64_t{format.folders} + format.files, area_limits.entries);
    const FileTree::Limits limits{std::min(bytes, area_limits.bytes), static_cast<std::uint32_t>(entries)};
    return {format, std::make_shared<FileTree>(limits), {}};
}

std::vector<std::uint8_t> Storage::save_bytes() const {
    detail::BinaryWriter writer;
    writer.u32(signature);
    writer.u32(version);
    writer.boolean(save != nullptr);
    if (save) save_area(*save, writer);
    writer.u32(static_cast<std::uint32_t>(extra.size()));
    for (const auto& [id, area] : extra) {
        writer.u64(id);
        save_area(area, writer);
    }
    writer.u32(static_cast<std::uint32_t>(secure_values.size()));
    for (const auto& [slot, value] : secure_values) {
        writer.u32(slot.first);
        writer.u32(slot.second);
        writer.u64(value);
    }
    return std::move(writer).take();
}

bool Storage::load_save(std::span<const std::uint8_t> bytes) {
    try {
        detail::BinaryReader reader{bytes};
        if (reader.u32() != signature || reader.u32() != version) return false;
        std::unique_ptr<SaveArea> loaded_save;
        decltype(extra) loaded_extra;
        decltype(secure_values) loaded_values;
        if (reader.boolean()) loaded_save = std::make_unique<SaveArea>(load_area(reader));
        const auto areas = reader.u32();
        if (areas > maximum_extra_areas) return false;
        for (std::uint32_t index = 0; index < areas; ++index) {
            const auto id = reader.u64();
            loaded_extra[id] = load_area(reader);
        }
        const auto values = reader.u32();
        if (values > maximum_secure_values) return false;
        for (std::uint32_t index = 0; index < values; ++index) {
            const auto slot = reader.u32();
            const auto title = reader.u32();
            loaded_values[{slot, title}] = reader.u64();
        }
        if (!reader.exhausted()) return false;
        save = std::move(loaded_save);
        extra = std::move(loaded_extra);
        secure_values = std::move(loaded_values);
        return true;
    } catch (const SaveStateError&) {
        return false;
    }
}

} // namespace ravenemu::n3ds
