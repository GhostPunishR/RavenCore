#include "serial/serial_interface.hpp"

#include "support/big_endian.hpp"

namespace ravenemu::n64 {
namespace {

constexpr std::uint32_t rdram_address_mask = 0x00FFFFF8;

} // namespace

std::uint32_t SerialInterface::read(std::uint32_t address) const noexcept {
    switch (address & 0x1CU) {
    case 0x00: return rdram_address_;
    case 0x18:
        return (busy_ ? 0x0001U : 0U) | (interrupts_.pending(RcpInterrupt::serial) ? 0x1000U : 0U);
    default: return 0;
    }
}

void SerialInterface::write(std::uint32_t address, std::uint32_t value) noexcept {
    switch (address & 0x1CU) {
    case 0x00: rdram_address_ = value & rdram_address_mask; break;
    case 0x04: // de la PIF vers la mémoire
        if (busy_) return;
        chip_.before_read();
        rdram_.copy_in(rdram_address_, chip_.ram());
        start_dma();
        break;
    case 0x10: // de la mémoire vers la PIF
        if (busy_) return;
        rdram_.copy_out(rdram_address_, chip_.ram());
        chip_.written();
        start_dma();
        break;
    case 0x18: interrupts_.clear(RcpInterrupt::serial); break;
    default: break;
    }
}

std::uint32_t SerialInterface::read_chip(std::uint32_t address) noexcept {
    return load_big_endian<std::uint32_t>(chip_.ram().data() + (address & 0x3CU));
}

void SerialInterface::write_chip(std::uint32_t address, std::uint32_t value) noexcept {
    store_big_endian(chip_.ram().data() + (address & 0x3CU), value);
    chip_.written();
    interrupts_.raise(RcpInterrupt::serial);
}

void SerialInterface::start_dma() noexcept {
    busy_ = true;
    scheduler_.after(Event::serial_dma, dma_duration);
}

void SerialInterface::finish_dma() noexcept {
    busy_ = false;
    interrupts_.raise(RcpInterrupt::serial);
}

} // namespace ravenemu::n64
