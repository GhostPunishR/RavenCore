#include "machine/machine.hpp"

#include "disk/drive_firmware.hpp"
#include "ravenemu/core.hpp"

#include <utility>

namespace ravenemu::n64 {
namespace {

Eeprom::Size eeprom_size(SaveType type) noexcept {
    switch (type) {
    case SaveType::automatic: // un jeu sans EEPROM ne la cherche pas
    case SaveType::eeprom_4k: return Eeprom::Size::kbit4;
    case SaveType::eeprom_16k: return Eeprom::Size::kbit16;
    default: return Eeprom::Size::absent;
    }
}

std::shared_ptr<const Rom> cartridge(std::shared_ptr<const Rom> rom, const std::shared_ptr<Disk>& disk) {
    if (!rom) rom = Rom::none();
    if (!rom->present() && !disk) throw RomLoadError("Ni cartouche ni disque dans la console");
    return rom;
}

std::shared_ptr<const Rom> firmware_for(const std::shared_ptr<Disk>& disk, std::shared_ptr<const Rom> firmware) {
    if (!disk) return nullptr;
    return firmware && firmware_fits(*firmware, disk->region()) ? std::move(firmware) : blank_firmware(disk->region());
}

} // namespace

Machine::Machine(std::shared_ptr<const Rom> rom, MachineOptions options)
    : rom_(cartridge(std::move(rom), options.disk)), save_(options.save ? std::move(options.save) : std::make_shared<SaveData>()),
      save_type_(options.save_type == SaveType::automatic ? declared_save_type(*rom_) : options.save_type),
      rdram_(options.expansion_pak ? Rdram::expanded_size : Rdram::standard_size), mips_(pins_),
      signal_(rdram_, mips_, scheduler_), display_(rdram_, signal_.memory(), mips_, scheduler_), signal_program_(signal_, display_),
      video_(rom_->header().tv, rdram_, mips_, scheduler_), audio_(video_.clock(), rdram_, mips_, scheduler_),
      save_memory_(save_->cartridge(), save_type_), disk_(std::move(options.disk)),
      disk_firmware_(firmware_for(disk_, std::move(options.disk_firmware))),
      disk_drive_(disk_ ? std::make_unique<DiskDrive>(disk_, pins_, scheduler_, wall_clock_) : nullptr),
      peripheral_(*rom_, save_memory_, disk_drive_.get(), disk_firmware_.get(), rdram_, mips_, scheduler_),
      peripheral_chip_(*save_, eeprom_size(save_type_), wall_clock_, has_real_time_clock(*rom_)), serial_(rdram_, peripheral_chip_, mips_, scheduler_),
      bus_(rdram_, rdram_interface_, signal_, display_, mips_, video_, audio_, peripheral_, serial_), cpu_(bus_, pins_, scheduler_) {
    peripheral_chip_.port(0).set_controller({.connected = true});
    boot();
}

void Machine::run_field() {
    field_finished_ = false;
    while (!field_finished_) {
        cpu_.run();
        scheduler_.dispatch([this](Event event) { handle(event); });
    }
}

void Machine::handle(Event event) {
    switch (event) {
    case Event::signal_processor: run_signal_program(); break;
    case Event::display_processor: display_.advance(); break;
    case Event::timer: cpu_.system().reach_compare(); break;
    case Event::video_interrupt: video_.reach_interrupt_line(); break;
    case Event::video_field:
        if (video_.advance()) field_finished_ = true;
        break;
    case Event::cartridge_dma: peripheral_.finish_dma(); break;
    case Event::cartridge_write: peripheral_.finish_write(); break;
    case Event::serial_dma: serial_.finish_dma(); break;
    case Event::audio_buffer: audio_.finish_buffer(); break;
    case Event::disk_command: disk_drive_->finish_command(); break;
    case Event::disk_sector: disk_drive_->reach_sector(); break;
    case Event::count: break;
    }
}

// Le RSP avance à côté du processeur par tranches courtes, une instruction par
// cycle : chacun voit les écritures de l'autre avec au plus une tranche de retard.
void Machine::run_signal_program() noexcept {
    constexpr std::uint32_t slice = 128;
    signal_program_.run(slice);
    if (signal_.running()) scheduler_.after(Event::signal_processor, rcp_cycles(slice));
}

} // namespace ravenemu::n64
