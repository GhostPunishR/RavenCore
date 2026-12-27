#include "serial/transfer_pak.hpp"

namespace ravenemu::n64 {
namespace {

// Les registres se répètent sur 4 Kio ; un octet suffit, répété sur le bloc.
constexpr std::uint32_t power_register = 0x8;
constexpr std::uint32_t bank_register = 0xA;
constexpr std::uint32_t status_register = 0xB;
constexpr std::uint32_t window = 0xC000;
constexpr std::uint32_t window_size = 0x4000;

constexpr std::uint8_t power_on = 0x84;
constexpr std::uint8_t power_off = 0xFE;

constexpr std::uint8_t status_open = 0x01;
constexpr std::uint8_t status_was_reset = 0x08;
constexpr std::uint8_t status_no_game = 0x40;
constexpr std::uint8_t status_powered = 0x80;

} // namespace

void TransferPak::unplug() noexcept {
    powered_ = false;
    open_ = false;
    was_reset_ = false;
    bank_ = 0;
}

void TransferPak::restart_game() noexcept {
    was_reset_ = true;
    if (!game_) return;
    try {
        game_->reset();
    } catch (...) {
        // Plus de mémoire pour une cartouche neuve : l'ancienne reste en place.
    }
}

std::uint8_t TransferPak::status() noexcept {
    std::uint8_t value = game_ ? 0 : status_no_game;
    if (powered_) value |= status_powered;
    if (powered_ && open_) value |= status_open;
    if (was_reset_) value |= status_was_reset;
    was_reset_ = false;
    return value;
}

void TransferPak::read(std::uint32_t address, std::span<std::uint8_t, block_size> data) noexcept {
    if (address >= window) {
        const auto start = bank_ * window_size + (address - window);
        for (std::uint32_t i = 0; i < block_size; ++i) data[i] = powered_ && open_ && game_ ? game_->read(static_cast<std::uint16_t>(start + i)) : std::uint8_t{0};
        return;
    }
    std::uint8_t value = 0;
    if ((address >> 12U) == power_register) value = powered_ ? power_on : std::uint8_t{0};
    if ((address >> 12U) == bank_register) value = bank_;
    if ((address >> 12U) == status_register) value = status();
    std::ranges::fill(data, value);
}

void TransferPak::write(std::uint32_t address, std::span<const std::uint8_t, block_size> data) noexcept {
    if (address >= window) {
        if (!powered_ || !open_ || !game_) return;
        const auto start = bank_ * window_size + (address - window);
        for (std::uint32_t i = 0; i < block_size; ++i) game_->write(static_cast<std::uint16_t>(start + i), data[i]);
        return;
    }
    const auto value = data.back();
    if ((address >> 12U) == power_register) {
        if (value == power_on && !powered_) {
            powered_ = true;
            restart_game();
        }
        if (value == power_off) unplug();
    }
    if (!powered_) return;
    if ((address >> 12U) == bank_register) bank_ = value & 3U;
    if ((address >> 12U) == status_register) {
        // Ouvrir la fenêtre redémarre la cartouche.
        if ((value & 1U) != 0 && !open_) restart_game();
        open_ = (value & 1U) != 0;
    }
}

} // namespace ravenemu::n64
