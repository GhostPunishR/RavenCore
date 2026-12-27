#include "serial/controller_port.hpp"

#include "serial/joybus_checksum.hpp"

#include <algorithm>

namespace ravenemu::n64 {
namespace {

constexpr std::uint8_t accessory_present = 0x01;
constexpr std::uint8_t accessory_absent = 0x02;
constexpr std::uint8_t accessory_changed = 0x03;
constexpr std::uint8_t address_error = 0x04;

// Un Rumble Pak se reconnaît en lisant ces adresses ; le moteur est plus haut.
constexpr std::uint32_t rumble_identity = 0x8000;
constexpr std::uint32_t rumble_motor = 0xC000;
constexpr std::uint8_t rumble_mark = 0x80;

} // namespace

void ControllerPort::insert(Accessory accessory) noexcept {
    if (accessory == accessory_) return;
    accessory_ = accessory;
    changed_ = true;
    motor_ = false;
    transfer_pak_.unplug();
}

void ControllerPort::plug_voice_unit(VoiceRegion region) {
    if (!voice_unit_) voice_unit_.emplace(region);
}

void ControllerPort::reset() noexcept {
    if (voice_unit_) voice_unit_->reset();
}

JoybusReply ControllerPort::answer(std::span<const std::uint8_t> sent) noexcept {
    if (voice_unit_) return voice_unit_->answer(sent);
    if (!controller_.connected) return {};
    switch (static_cast<JoybusCommand>(sent[0])) {
    case JoybusCommand::identify:
    case JoybusCommand::reset: return identity();
    case JoybusCommand::read_buttons:
        return {static_cast<std::uint8_t>(controller_.buttons >> 8U), static_cast<std::uint8_t>(controller_.buttons),
                static_cast<std::uint8_t>(controller_.stick_x), static_cast<std::uint8_t>(controller_.stick_y)};
    case JoybusCommand::read_accessory: return read_accessory(sent.subspan(1));
    case JoybusCommand::write_accessory: return write_accessory(sent.subspan(1));
    default: return {};
    }
}

JoybusReply ControllerPort::identity() noexcept {
    std::uint8_t status = accessory_absent;
    if (accessory_ != Accessory::none) status = changed_ ? accessory_changed : accessory_present;
    if (address_refused_) status = static_cast<std::uint8_t>(status | address_error);
    changed_ = false;
    address_refused_ = false;
    return {0x05, 0x00, status};
}

bool ControllerPort::take_address(std::span<const std::uint8_t> sent, std::uint32_t& address) noexcept {
    const std::uint32_t word = (static_cast<std::uint32_t>(sent[0]) << 8U) | sent[1];
    address = word & joybus_block_mask;
    address_refused_ = joybus_address_checksum(address) != (word & ~joybus_block_mask);
    return !address_refused_;
}

// Sans accessoire, la manette répond quand même, mais rend l'inverse de la somme
// de contrôle : c'est ainsi que le jeu sait qu'il n'y a rien.
JoybusReply ControllerPort::read_accessory(std::span<const std::uint8_t> sent) noexcept {
    if (sent.size() < 2) return {};
    JoybusReply reply;
    reply.length = block_size + 1;
    std::uint32_t address = 0;
    const bool answers = take_address(sent, address) && accessory_ != Accessory::none;
    const auto data = std::span{reply.bytes}.first<block_size>();
    // Le Controller Pak ne regarde pas le bit haut de l'adresse.
    if (answers && accessory_ == Accessory::controller_pak) std::ranges::copy(pak_.subspan(address % pak_.size(), block_size), data.begin());
    if (answers && accessory_ == Accessory::rumble_pak && address >= rumble_identity && address < rumble_motor) std::ranges::fill(data, rumble_mark);
    if (answers && accessory_ == Accessory::transfer_pak) transfer_pak_.read(address, data);
    const auto checksum = joybus_data_checksum(data);
    reply.bytes[block_size] = answers ? checksum : static_cast<std::uint8_t>(~checksum);
    return reply;
}

JoybusReply ControllerPort::write_accessory(std::span<const std::uint8_t> sent) noexcept {
    if (sent.size() < 2 + block_size) return {};
    std::uint32_t address = 0;
    const bool answers = take_address(sent, address) && accessory_ != Accessory::none;
    const auto data = sent.subspan<2, block_size>();
    if (answers && accessory_ == Accessory::controller_pak) std::ranges::copy(data, pak_.subspan(address % pak_.size(), block_size).begin());
    if (answers && accessory_ == Accessory::rumble_pak && address >= rumble_motor) motor_ = (data.back() & 1U) != 0;
    if (answers && accessory_ == Accessory::transfer_pak) transfer_pak_.write(address, data);
    const auto checksum = joybus_data_checksum(data);
    return {answers ? checksum : static_cast<std::uint8_t>(~checksum)};
}

} // namespace ravenemu::n64
