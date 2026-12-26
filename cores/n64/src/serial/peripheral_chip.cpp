#include "serial/peripheral_chip.hpp"

#include <algorithm>

namespace ravenemu::n64 {
namespace {

constexpr std::uint8_t skip_channel = 0x00;
constexpr std::uint8_t reset_channel = 0xFD;
constexpr std::uint8_t end_of_commands = 0xFE;
constexpr std::uint8_t padding = 0xFF;

constexpr std::uint8_t no_device = 0x80;
constexpr std::uint8_t wrong_length = 0x40;

constexpr std::uint8_t identify = 0x00;
constexpr std::uint8_t read_buttons = 0x01;
constexpr std::uint8_t reset_and_identify = 0xFF;

} // namespace

void PeripheralChip::written() noexcept {
    auto& command = ram_.back();
    if ((command & run_exchanges) != 0) {
        exchanges_ready_ = true;
        command = static_cast<std::uint8_t>(command & ~run_exchanges);
    }
    // Fin du contrôle de la cartouche au démarrage : la PIF répond qu'il est bon.
    if ((command & acknowledge_checksum) != 0) command = 0x80;
    if ((command & clear_ram) != 0) ram_.fill(0);
}

void PeripheralChip::before_read() noexcept {
    if (!exchanges_ready_) return;
    std::size_t position = 0;
    std::size_t channel = 0;
    while (position + 1 < ram_size) {
        const auto sent = ram_[position];
        if (sent == end_of_commands) break;
        if (sent == padding) {
            ++position;
            continue;
        }
        if (sent == skip_channel || sent == reset_channel) {
            ++position;
            ++channel;
            continue;
        }
        const auto expected = ram_[position + 1];
        if (expected == end_of_commands) break;
        const std::size_t sent_count = sent & 0x3FU;
        const std::size_t expected_count = expected & 0x3FU;
        // Un échange qui déborde de la RAM n'a pas lieu.
        if (position + 2 + sent_count + expected_count > ram_size) break;
        exchange(channel, position, sent_count, expected_count);
        position += 2 + sent_count + expected_count;
        ++channel;
    }
}

void PeripheralChip::exchange(std::size_t channel, std::size_t header, std::size_t sent, std::size_t expected) noexcept {
    auto& status = ram_[header + 1];
    status = static_cast<std::uint8_t>(status & 0x3FU);
    if (channel >= port_count || !controllers[channel].connected || sent == 0) {
        status = static_cast<std::uint8_t>(status | no_device);
        return;
    }

    const auto& controller = controllers[channel];
    const auto reply = std::span{ram_}.subspan(header + 2 + sent, expected);
    std::array<std::uint8_t, 4> answer{};
    std::size_t length = 0;
    switch (ram_[header + 2]) {
    case identify:
    case reset_and_identify:
        answer = {0x05, 0x00, 0x00}; // manette, sans rien dans son port
        length = 3;
        break;
    case read_buttons:
        answer = {static_cast<std::uint8_t>(controller.buttons >> 8U), static_cast<std::uint8_t>(controller.buttons),
                  static_cast<std::uint8_t>(controller.stick_x), static_cast<std::uint8_t>(controller.stick_y)};
        length = 4;
        break;
    default:
        status = static_cast<std::uint8_t>(status | no_device);
        return;
    }
    std::copy_n(answer.begin(), std::min(length, expected), reply.begin());
    if (expected != length) status = static_cast<std::uint8_t>(status | wrong_length);
}

} // namespace ravenemu::n64
