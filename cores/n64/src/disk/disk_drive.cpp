#include "disk/disk_drive.hpp"

#include "support/big_endian.hpp"

#include <algorithm>
#include <utility>

namespace ravenemu::n64 {
namespace {

// Registres, à partir de 0x05000500.
enum Register : std::uint32_t {
    data_register = 0x00,
    command_register = 0x08, // STATUS en lecture
    track_register = 0x0C,
    transfer_register = 0x10,
    sequencer_register = 0x18,
    sector_register = 0x1C,
    reset_register = 0x20,
    sector_byte_register = 0x28,
    identity_register = 0x40,
};

// Bits de STATUS.
constexpr unsigned data_request = 0x4000;
constexpr unsigned c2_request = 0x1000;
constexpr unsigned transfer_interrupt = 0x0400;
constexpr unsigned command_interrupt = 0x0200;
constexpr unsigned disk_present = 0x0100;
constexpr unsigned busy = 0x0080;
constexpr unsigned reset_state = 0x0040;
constexpr unsigned motor_stopped = 0x0010;
constexpr unsigned head_retracted = 0x0008;
constexpr unsigned write_protected = 0x0004;
constexpr unsigned command_failed = 0x0002;
constexpr unsigned disk_changed = 0x0001;

// Bit de BM_CTL qui efface l'interruption d'une commande.
constexpr std::uint16_t clear_command_interrupt = 0x0100;
constexpr std::uint16_t reset_key = 0xAAAA;
constexpr std::uint16_t track_lock = 0x6000;

constexpr std::uint16_t retail_drive = 0x0003;
constexpr std::uint16_t development_drive = 0x0004;

// Causes d'échec.
constexpr std::uint16_t unknown_command = 0x0010;
constexpr std::uint16_t invalid_argument = 0x0020;

enum class Command : std::uint16_t {
    none = 0x00,
    seek_to_read = 0x01,
    seek_to_write = 0x02,
    recalibrate = 0x03,
    sleep = 0x04,
    start = 0x05,
    set_standby_delay = 0x06,
    set_sleep_delay = 0x07,
    clear_disk_change = 0x08,
    clear_reset = 0x09,
    read_version = 0x0A,
    set_disk_type = 0x0B,
    read_failures = 0x0C,
    standby = 0x0D,
    retry_track_lock = 0x0E,
    set_year_month = 0x0F,
    set_day_hour = 0x10,
    set_minute_second = 0x11,
    get_year_month = 0x12,
    get_day_hour = 0x13,
    get_minute_second = 0x14,
    set_led = 0x15,
    read_features = 0x1B,
    read_calibration = 0x1C,
    write_calibration = 0x1D,
};

// Durées estimées : aucune mesure n'est publiée. Un jeu doit seulement ne pas
// voir une commande finir à l'instant.
constexpr Cycles simple_command_time = cpu_frequency / 2'000;
constexpr Cycles settle_time = cpu_frequency / 100;
constexpr Cycles full_stroke_time = cpu_frequency / 15;
constexpr Cycles motor_start_time = cpu_frequency / 4;

} // namespace

DiskDrive::DiskDrive(std::shared_ptr<Disk> disk, InterruptPins& pins, Scheduler& scheduler, const WallClock& clock)
    : disk_(std::move(disk)), pins_(pins), scheduler_(scheduler), transfer_(*disk_, scheduler), clock_(clock) {}

std::uint32_t DiskDrive::read_word(std::uint32_t address) noexcept {
    const std::uint32_t offset = (address - base) & ~3U;
    if (offset == registers + command_register) {
        // Lire l'état prend acte de l'interruption du secteur, pas de celle d'une commande.
        const auto value = status();
        transfer_.acknowledge();
        update_interrupt();
        return static_cast<std::uint32_t>(value) << 16U;
    }
    std::array<std::uint8_t, 4> word;
    read(base + offset, word);
    return load_big_endian<std::uint32_t>(word.data());
}

void DiskDrive::write_word(std::uint32_t address, std::uint32_t value) noexcept {
    const std::uint32_t offset = (address - base) & ~3U;
    if (offset >= registers && offset < sequencer_memory) {
        write_register(offset - registers, static_cast<std::uint16_t>(value >> 16U));
        return;
    }
    std::array<std::uint8_t, 4> word;
    store_big_endian(word.data(), value);
    write(base + offset, word);
}

void DiskDrive::read(std::uint32_t address, std::span<std::uint8_t> target) noexcept {
    const std::uint32_t offset = address - base;
    if (offset < sector_buffer) {
        transfer_.read_c2_buffer(target);
    } else if (offset < registers) {
        transfer_.read_sector_buffer(offset - sector_buffer, target);
    } else {
        for (std::size_t i = 0; i < target.size(); ++i) {
            const std::uint32_t at = offset + static_cast<std::uint32_t>(i);
            target[i] = 0;
            if (at >= sequencer_memory && at < mapped_size) target[i] = sequencer_memory_[at - sequencer_memory];
            if (at < sequencer_memory && (at & 2U) == 0) {
                const unsigned value = read_register((at - registers) & ~3U);
                target[i] = static_cast<std::uint8_t>((at & 1U) == 0 ? value >> 8U : value);
            }
        }
    }
}

void DiskDrive::write(std::uint32_t address, std::span<const std::uint8_t> source) noexcept {
    const std::uint32_t offset = address - base;
    if (offset >= sector_buffer && offset < registers) transfer_.write_sector_buffer(offset - sector_buffer, source);
    if (offset < sequencer_memory) return;
    const auto place = std::span{sequencer_memory_}.subspan(offset - sequencer_memory);
    std::copy_n(source.data(), std::min(source.size(), place.size()), place.data());
}

std::uint16_t DiskDrive::status() const noexcept {
    const auto bit = [](bool raised, unsigned value) { return raised ? value : 0U; };
    return static_cast<std::uint16_t>(disk_present | bit(transfer_.data_request(), data_request) | bit(transfer_.c2_request(), c2_request)
                                      | bit(transfer_.interrupt(), transfer_interrupt) | bit(command_interrupt_, command_interrupt) | bit(busy_, busy)
                                      | bit(reset_state_, reset_state) | bit(motor_stopped_, motor_stopped) | bit(head_retracted_, head_retracted)
                                      | bit(write_protected_, write_protected) | bit(failures_ != 0, command_failed) | bit(disk_changed_, disk_changed));
}

std::uint16_t DiskDrive::read_register(std::uint32_t offset) const noexcept {
    switch (offset) {
    case data_register: return data_;
    case command_register: return status();
    case track_register: return static_cast<std::uint16_t>((static_cast<unsigned>(position_.head) << 12U) | position_.track | (track_locked_ ? track_lock : 0U));
    case transfer_register: return transfer_.status();
    case sequencer_register: return sequencer_;
    case sector_register: return static_cast<std::uint16_t>(transfer_.current_sector() << 8U);
    case sector_byte_register: return transfer_.sector_byte();
    case identity_register: return disk_->region() == DiskRegion::development ? development_drive : retail_drive;
    default: return 0;
    }
}

void DiskDrive::write_register(std::uint32_t offset, std::uint16_t value) noexcept {
    switch (offset) {
    case data_register: data_ = value; break;
    case command_register: begin_command(value); break;
    case transfer_register:
        if ((value & clear_command_interrupt) != 0) command_interrupt_ = false;
        transfer_.control(value, position_, seeking_to_write_);
        break;
    case sequencer_register: sequencer_ = value; break;
    case reset_register:
        if (value == reset_key) power_on();
        break;
    case sector_byte_register: transfer_.set_sector_byte(static_cast<std::uint8_t>(value)); break;
    default: break;
    }
    update_interrupt();
}

void DiskDrive::update_interrupt() noexcept { pins_.set(InterruptPins::cartridge, command_interrupt_ || transfer_.interrupt_visible()); }

// Comme à l'allumage : le lecteur dit qu'il a été remis à zéro et que le disque a
// pu changer, jusqu'à ce que le jeu en prenne acte.
void DiskDrive::power_on() noexcept {
    transfer_.stop();
    set_mechanism(false, false);
    position_ = {};
    disk_type_ = 0;
    command_interrupt_ = write_protected_ = false;
    failures_ = 0;
    reset_state_ = disk_changed_ = true;
    pending_ = false;
    busy_ = true;
    scheduler_.after(Event::disk_command, simple_command_time);
}

void DiskDrive::begin_command(std::uint16_t command) noexcept {
    if (busy_) return;
    command_ = command;
    pending_ = busy_ = true;
    scheduler_.after(Event::disk_command, command_time());
}

Cycles DiskDrive::command_time() const noexcept {
    const auto command = static_cast<Command>(command_);
    const bool moves = command == Command::seek_to_read || command == Command::seek_to_write || command == Command::recalibrate || command == Command::start;
    if (!moves) return simple_command_time;
    const unsigned target = command == Command::seek_to_read || command == Command::seek_to_write ? data_ & 0x0FFFU : 0U;
    const unsigned distance = target > position_.track ? target - position_.track : position_.track - target;
    return settle_time + full_stroke_time * distance / DiskGeometry::track_count + (motor_stopped_ ? motor_start_time : 0);
}

void DiskDrive::finish_command() noexcept {
    busy_ = false;
    if (!std::exchange(pending_, false)) return;
    if (static_cast<Command>(command_) != Command::read_failures) failures_ = 0;
    write_protected_ = false;
    execute();
    command_interrupt_ = true;
    update_interrupt();
}

void DiskDrive::reach_sector() noexcept {
    transfer_.reach_sector();
    update_interrupt();
}

// Moteur en marche ou non, tête sur le disque ou rentrée.
void DiskDrive::set_mechanism(bool motor, bool head) noexcept {
    motor_stopped_ = !motor;
    head_retracted_ = !head;
    if (!head) track_locked_ = seeking_to_write_ = false;
}

void DiskDrive::seek(bool to_write) noexcept {
    const TrackPosition target{static_cast<std::uint8_t>(data_ >> 12U), static_cast<std::uint16_t>(data_ & 0x0FFFU)};
    seeking_to_write_ = false;
    if (target.head >= DiskGeometry::head_count || target.track >= DiskGeometry::track_count) {
        failures_ = invalid_argument;
        return;
    }
    // Seul un lecteur de développement écrit partout.
    const bool writable = disk_->region() == DiskRegion::development
        || DiskGeometry::zone_writable(DiskGeometry::zone_of(target.head, target.track), disk_type_);
    set_mechanism(true, true);
    position_ = target;
    track_locked_ = true;
    seeking_to_write_ = to_write && writable;
    write_protected_ = to_write && !writable;
}

void DiskDrive::execute() noexcept {
    switch (static_cast<Command>(command_)) {
    case Command::seek_to_read: seek(false); break;
    case Command::seek_to_write: seek(true); break;
    case Command::recalibrate:
    case Command::start:
        set_mechanism(true, true);
        position_ = {};
        track_locked_ = true;
        seeking_to_write_ = false;
        break;
    case Command::sleep: set_mechanism(false, false); break;
    case Command::standby: set_mechanism(true, false); break;
    case Command::clear_disk_change: disk_changed_ = false; break;
    case Command::clear_reset: reset_state_ = disk_changed_ = false; break;
    case Command::read_version: data_ = (data_ & 1U) != 0 ? 0x5300 : disk_->region() == DiskRegion::development ? 0x1114 : 0x0114; break;
    case Command::set_disk_type: disk_type_ = static_cast<std::uint8_t>(data_ & 0x0FU); break;
    case Command::read_failures: data_ = std::exchange(failures_, std::uint16_t{0}); break;
    case Command::set_year_month: clock_.write_year_month(data_); break;
    case Command::set_day_hour: clock_.write_day_hour(data_); break;
    case Command::set_minute_second: clock_.write_minute_second(data_); break;
    case Command::get_year_month: data_ = clock_.read_year_month(); break;
    case Command::get_day_hour: data_ = clock_.read_day_hour(); break;
    case Command::get_minute_second: data_ = clock_.read_minute_second(); break;
    case Command::read_features: data_ = 0x0001; break; // l'arrêt freiné, qui est un arrêt
    case Command::read_calibration: data_ &= 0xFF00U; break;
    case Command::write_calibration: data_ = 0; break;
    case Command::none:
    case Command::set_standby_delay:
    case Command::set_sleep_delay:
    case Command::retry_track_lock:
    case Command::set_led: break;
    default: failures_ = unknown_command; break;
    }
}

} // namespace ravenemu::n64
