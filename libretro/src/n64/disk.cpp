#include "n64/disk.hpp"

#include "common/frontend.hpp"
#include "common/system_file.hpp"

#include "disk/drive_firmware.hpp"
#include "ravenemu/core.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace ravenemu::libretro {
namespace {

// Celle du joueur, sous les noms que cherchent aussi d'autres cœurs ; à défaut,
// une mémoire vide.
std::shared_ptr<const n64::Rom> read_firmware(n64::DiskRegion region) {
    auto image = read_system_file({"64DD_IPL.bin", "Mupen64plus/IPL.n64"}, {n64::firmware_end - n64::firmware_base}, "mémoire du 64DD");
    if (image.empty()) {
        log_line(RETRO_LOG_INFO, "mémoire du 64DD (64DD_IPL.bin) absente du dossier système : le disque démarre sans elle");
        return n64::blank_firmware(region);
    }
    try {
        auto firmware = std::make_shared<const n64::Rom>(std::move(image));
        if (n64::firmware_fits(*firmware, region)) return firmware;
        log_line(RETRO_LOG_WARN, "mémoire du 64DD d'une autre région que le disque : ignorée");
    } catch (const RomLoadError& error) {
        log_line(RETRO_LOG_WARN, std::string{"mémoire du 64DD ignorée : "} + error.what());
    }
    return n64::blank_firmware(region);
}

} // namespace

bool N64Disk::is_image(std::span<const std::uint8_t> file) noexcept {
    return file.size() == n64::DiskGeometry::numbered_size || file.size() == n64::DiskGeometry::physical_size;
}

void N64Disk::load(std::span<const std::uint8_t> image, std::shared_ptr<n64::SaveData> console) {
    try {
        disk_ = std::make_shared<n64::Disk>(std::vector<std::uint8_t>(image.begin(), image.end()));
    } catch (const RomLoadError& error) {
        throw RomLoadError(std::string{"disque 64DD : "} + error.what());
    }
    firmware_ = read_firmware(disk_->region());
    console_ = std::move(console);
    if (!console_) return;
    const auto written = disk_->writable_area();
    save_ram_.assign(console_->bytes().begin(), console_->bytes().end());
    save_ram_.insert(save_ram_.end(), written.begin(), written.end());
}

std::span<std::uint8_t> N64Disk::memory(unsigned id) noexcept {
    if (id == RETRO_MEMORY_SAVE_RAM) return save_ram_;
    if (id == save_ram && disk_ && !console_) return disk_->writable_area();
    return {};
}

void N64Disk::import_saves_once() {
    if (std::exchange(imported_, true) || !console_) return;
    const std::span saved{save_ram_};
    std::ranges::copy(saved.first(n64::SaveData::size), console_->bytes().begin());
    std::ranges::copy(saved.subspan(n64::SaveData::size), disk_->writable_area().begin());
}

void N64Disk::update_saves() {
    if (!console_) return;
    std::ranges::copy(console_->bytes(), save_ram_.begin());
    if (const auto change = disk_->take_change()) {
        const auto written = disk_->writable_area().subspan(change->offset, change->length);
        std::ranges::copy(written, save_ram_.begin() + static_cast<std::ptrdiff_t>(n64::SaveData::size + change->offset));
    }
}

} // namespace ravenemu::libretro
