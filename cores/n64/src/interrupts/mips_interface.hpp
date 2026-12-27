#pragma once

#include "interrupts/interrupt_pins.hpp"

#include <cstdint>

// MI (0x04300000) : rassemble les interruptions du RCP et les présente au
// processeur sur une seule ligne, IP2.
namespace ravenemu::n64 {

enum class RcpInterrupt : std::uint8_t {
    signal_processor = 0x01,
    serial = 0x02,
    audio = 0x04,
    video = 0x08,
    peripheral = 0x10,
    display_processor = 0x20,
};

class MipsInterface {
public:
    explicit MipsInterface(InterruptPins& pins) noexcept : pins_(pins) {}

    void raise(RcpInterrupt source) noexcept {
        pending_ = static_cast<std::uint8_t>(pending_ | static_cast<std::uint8_t>(source));
        update();
    }
    void clear(RcpInterrupt source) noexcept {
        pending_ = static_cast<std::uint8_t>(pending_ & ~static_cast<std::uint8_t>(source));
        update();
    }
    [[nodiscard]] bool pending(RcpInterrupt source) const noexcept {
        return (pending_ & static_cast<std::uint8_t>(source)) != 0;
    }

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept {
        switch (address & 0x0CU) {
        case 0x00: return mode_;
        case 0x04: return version;
        case 0x08: return pending_;
        default: return mask_;
        }
    }

    void write(std::uint32_t address, std::uint32_t value) noexcept {
        switch (address & 0x0CU) {
        case 0x00: write_mode(value); break;
        case 0x0C: write_mask(value); break;
        default: break; // VERSION et INTR ne s'écrivent pas
        }
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(mode_, pending_, mask_); }

private:
    static constexpr std::uint32_t version = 0x02020102;
    static constexpr std::uint32_t repeat_bit = 0x080;
    static constexpr std::uint32_t test_bit = 0x100;
    static constexpr std::uint32_t upper_bit = 0x200;

    void update() noexcept { pins_.set(InterruptPins::rcp, (pending_ & mask_) != 0); }

    // Chaque drapeau a un bit pour le baisser et un pour le lever ; les deux
    // ensemble ne changent rien.
    static void set_or_clear(std::uint32_t& target, std::uint32_t flag, bool clear, bool set) noexcept {
        if (clear == set) return;
        target = set ? target | flag : target & ~flag;
    }

    void write_mode(std::uint32_t value) noexcept {
        // La longueur de répétition n'est prise qu'avec « lever la répétition ».
        const bool clear_repeat = (value & 0x080U) != 0;
        const bool set_repeat = (value & 0x100U) != 0;
        if (set_repeat && !clear_repeat) mode_ = (mode_ & ~0x7FU) | (value & 0x7FU);
        set_or_clear(mode_, repeat_bit, clear_repeat, set_repeat);
        set_or_clear(mode_, test_bit, (value & 0x0200U) != 0, (value & 0x0400U) != 0);
        if ((value & 0x0800U) != 0) clear(RcpInterrupt::display_processor);
        set_or_clear(mode_, upper_bit, (value & 0x1000U) != 0, (value & 0x2000U) != 0);
    }

    void write_mask(std::uint32_t value) noexcept {
        std::uint32_t mask = mask_;
        for (unsigned source = 0; source < 6; ++source) {
            set_or_clear(mask, 1U << source, ((value >> (source * 2U)) & 1U) != 0, ((value >> (source * 2U + 1U)) & 1U) != 0);
        }
        mask_ = static_cast<std::uint8_t>(mask);
        update();
    }

    InterruptPins& pins_;
    std::uint32_t mode_ = 0;
    std::uint8_t pending_ = 0;
    std::uint8_t mask_ = 0;
};

} // namespace ravenemu::n64
