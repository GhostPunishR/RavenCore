#include "disk/buffer_manager.hpp"

#include <algorithm>
#include <utility>

namespace ravenemu::n64 {
namespace {

// Bits d'état (moitié haute de BM_STATUS).
constexpr std::uint16_t running_bit = 0x8000;
constexpr std::uint16_t two_blocks_bit = 0x0100;
// Un secteur illisible : les deux compteurs de correction pleins, et l'erreur.
constexpr std::uint16_t sector_error_bits = 0x0061;

constexpr std::uint8_t sector_mask = 0xFF;

} // namespace

void BufferManager::control(std::uint16_t value, TrackPosition position, bool writable) noexcept {
    control_ = value;
    if ((value & reset) != 0) {
        stop();
    } else if ((value & start) != 0 && !running_) {
        position_ = position;
        reading_ = (value & read_mode) != 0;
        writable_ = writable;
        begin();
    }
}

void BufferManager::stop() noexcept {
    running_ = false;
    interrupt_ = data_request_ = c2_request_ = sector_error_ = false;
    scheduler_.cancel(Event::disk_sector);
}

// Le transfert commence quand le premier secteur du bloc passe sous la tête.
void BufferManager::begin() noexcept {
    constexpr Cycles turn = sector_time * sectors_per_block * DiskGeometry::blocks_per_track;
    half_ = (control_ & sector_mask) >= sectors_per_block ? 1 : 0;
    last_half_ = (control_ & two_blocks) == 0;
    sector_ = 0;
    running_ = true;
    const Cycles place = half_ * sectors_per_block * sector_time;
    scheduler_.after(Event::disk_sector, (place + turn - scheduler_.now % turn) % turn + sector_time);
}

// Sur console, le disque n'attend pas : un jeu trop lent perd un secteur et
// recommence. Ici le secteur suivant attend que le précédent soit pris.
void BufferManager::reach_sector() noexcept {
    const bool taken = !interrupt_ && (reading_ || !data_request_);
    if (taken && reading_) read_next();
    if (taken && !reading_) write_next();
    if (running_) scheduler_.after(Event::disk_sector, sector_time);
}

void BufferManager::read_next() noexcept {
    constexpr std::size_t data_end = DiskGeometry::user_sectors, c2_end = data_end + c2_sectors;
    data_request_ = sector_ < data_end;
    c2_request_ = sector_ == c2_end - 1;
    if (data_request_) load_sector();
    interrupt_ = sector_ < c2_end;
    if (++sector_ == sectors_per_block) next_block();
}

// Chaque interruption demande le secteur à écrire ensuite ; la dernière dit que
// tout est pris. Le lecteur calcule lui-même la correction.
void BufferManager::write_next() noexcept {
    constexpr std::size_t data_end = DiskGeometry::user_sectors;
    if (sector_ > 0 && sector_ <= data_end) store_sector(sector_ - 1U);
    if (sector_ == data_end && !last_half_) next_block();
    data_request_ = sector_ < data_end;
    interrupt_ = sector_ <= data_end;
    if (++sector_ == sectors_per_block) next_block();
}

void BufferManager::next_block() noexcept {
    sector_ = 0;
    if (std::exchange(last_half_, true)) running_ = false;
    else half_ ^= 1U;
}

void BufferManager::load_sector() noexcept {
    const auto block = disk_.geometry().block_at(position_.head, position_.track, half_);
    sector_error_ = !block || !disk_.readable(*block) || disk_.sector_size(*block) != last_byte_ + std::size_t{1};
    if (block) std::ranges::copy(disk_.sector(*block, sector_), buffer_.begin());
    else buffer_.fill(0);
}

void BufferManager::store_sector(std::size_t index) noexcept {
    const auto block = disk_.geometry().block_at(position_.head, position_.track, half_);
    if (writable_ && block) disk_.write_sector(*block, index, buffer_);
}

std::uint16_t BufferManager::status() const noexcept {
    return static_cast<std::uint16_t>((running_ ? running_bit : 0U) | (last_half_ ? 0U : two_blocks_bit) | (sector_error_ ? sector_error_bits : 0U));
}
std::uint8_t BufferManager::current_sector() const noexcept { return static_cast<std::uint8_t>(half_ * sectors_per_block + sector_); }

void BufferManager::read_sector_buffer(std::size_t offset, std::span<std::uint8_t> target) noexcept {
    for (std::size_t i = 0; i < target.size(); ++i) target[i] = buffer_[(offset + i) % buffer_.size()];
    if (reading_) data_request_ = false;
}
void BufferManager::write_sector_buffer(std::size_t offset, std::span<const std::uint8_t> source) noexcept {
    for (std::size_t i = 0; i < source.size(); ++i) buffer_[(offset + i) % buffer_.size()] = source[i];
    if (!reading_) data_request_ = false;
}
void BufferManager::read_c2_buffer(std::span<std::uint8_t> target) noexcept {
    std::ranges::fill(target, std::uint8_t{0});
    c2_request_ = false;
}

} // namespace ravenemu::n64
