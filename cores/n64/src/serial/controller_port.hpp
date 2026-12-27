#pragma once

#include "cartridge/save_data.hpp"
#include "input/controller.hpp"
#include "serial/joybus.hpp"
#include "serial/transfer_pak.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

// Une prise de manette, avec ce qu'on y a branché : la manette, et l'accessoire
// dans la manette.
namespace ravenemu::n64 {

enum class Accessory : std::uint8_t { none, controller_pak, rumble_pak, transfer_pak };

class ControllerPort {
public:
    explicit ControllerPort(std::span<std::uint8_t, SaveData::pak_size> pak) noexcept : pak_(pak) {}

    void set_controller(const ControllerState& state) noexcept { controller_ = state; }
    void insert(Accessory accessory) noexcept;
    // La cartouche Game Boy du Transfer Pak de cette manette.
    void insert_game(std::shared_ptr<gbc::GamePak> game) noexcept { transfer_pak_.insert(std::move(game)); }
    [[nodiscard]] bool rumbling() const noexcept { return motor_; }

    [[nodiscard]] JoybusReply answer(std::span<const std::uint8_t> sent) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(controller_.connected, controller_.buttons, controller_.stick_x, controller_.stick_y);
        archive(accessory_, changed_, address_refused_, motor_, transfer_pak_);
        archive.require(accessory_ <= Accessory::transfer_pak);
    }

private:
    static constexpr std::size_t block_size = 32;

    [[nodiscard]] JoybusReply identity() noexcept;
    [[nodiscard]] JoybusReply read_accessory(std::span<const std::uint8_t> sent) noexcept;
    [[nodiscard]] JoybusReply write_accessory(std::span<const std::uint8_t> sent) noexcept;
    // Sépare l'adresse de sa somme de contrôle ; faux si elle ne va pas avec.
    [[nodiscard]] bool take_address(std::span<const std::uint8_t> sent, std::uint32_t& address) noexcept;

    std::span<std::uint8_t, SaveData::pak_size> pak_;
    ControllerState controller_;
    Accessory accessory_ = Accessory::none;
    bool changed_ = false;         // depuis la dernière identification
    bool address_refused_ = false; // la dernière adresse reçue était fausse
    bool motor_ = false;
    TransferPak transfer_pak_;
};

} // namespace ravenemu::n64
