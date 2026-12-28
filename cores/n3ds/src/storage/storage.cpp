#include "storage/storage.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t signature = 0x5256'3344;  // « RV3D »
constexpr std::uint32_t version = 2, version_without_street_pass = 1;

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

void Storage::count_change(const SaveArea* replaced) noexcept { changes_ += 1 + (replaced ? replaced->tree->revision() : 0); }

void Storage::set_save(SaveArea area) {
    auto fresh = std::make_unique<SaveArea>(std::move(area));
    count_change(save_.get());
    save_ = std::move(fresh);
}

const SaveArea* Storage::extra(std::uint64_t id) const noexcept {
    const auto found = extra_.find(id);
    return found == extra_.end() ? nullptr : &found->second;
}

bool Storage::add_extra(std::uint64_t id, SaveArea area) {
    if (extra_.size() == maximum_extra_areas || !extra_.emplace(id, std::move(area)).second) return false;
    count_change(nullptr);
    return true;
}

bool Storage::remove_extra(std::uint64_t id) {
    const auto found = extra_.find(id);
    if (found == extra_.end()) return false;
    count_change(&found->second);
    extra_.erase(found);
    return true;
}

std::optional<std::uint64_t> Storage::secure_value(const SecureSlot& slot) const {
    const auto found = secure_values_.find(slot);
    return found == secure_values_.end() ? std::nullopt : std::optional{found->second};
}

bool Storage::set_secure_value(const SecureSlot& slot, std::uint64_t value) {
    if (secure_values_.size() == maximum_secure_values && !secure_values_.contains(slot)) return false;
    secure_values_[slot] = value;
    count_change(nullptr);
    return true;
}

std::uint64_t Storage::save_revision() const noexcept {
    auto total = changes_ + street_pass_->revision();
    if (save_) total += save_->tree->revision();
    for (const auto& [id, area] : extra_) total += area.tree->revision();
    return total;
}

std::vector<std::uint8_t> Storage::save_bytes() const {
    detail::BinaryWriter writer;
    writer.u32(signature);
    writer.u32(version);
    writer.boolean(save_ != nullptr);
    if (save_) save_area(*save_, writer);
    writer.u32(static_cast<std::uint32_t>(extra_.size()));
    for (const auto& [id, area] : extra_) {
        writer.u64(id);
        save_area(area, writer);
    }
    writer.u32(static_cast<std::uint32_t>(secure_values_.size()));
    for (const auto& [slot, value] : secure_values_) {
        writer.u32(slot.first);
        writer.u32(slot.second);
        writer.u64(value);
    }
    street_pass_->save(writer);
    return std::move(writer).take();
}

bool Storage::load_save(std::span<const std::uint8_t> bytes) {
    try {
        detail::BinaryReader reader{bytes};
        if (reader.u32() != signature) return false;
        const auto kept_version = reader.u32();
        if (kept_version != version && kept_version != version_without_street_pass) return false;
        std::unique_ptr<SaveArea> loaded_save;
        decltype(extra_) loaded_extra;
        decltype(secure_values_) loaded_values;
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
        auto loaded_boxes = std::make_shared<FileTree>(street_pass_limits);
        if (kept_version == version) loaded_boxes->load(reader);
        if (!reader.exhausted()) return false;
        // Le compte ne recule pas : le contenu d'avant y reste.
        changes_ = save_revision() + 1;
        save_ = std::move(loaded_save);
        extra_ = std::move(loaded_extra);
        secure_values_ = std::move(loaded_values);
        street_pass_ = std::move(loaded_boxes);
        return true;
    } catch (const SaveStateError&) {
        return false;
    }
}

} // namespace ravenemu::n3ds
