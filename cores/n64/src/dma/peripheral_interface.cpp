#include "dma/peripheral_interface.hpp"

#include "disk/drive_firmware.hpp"
#include "support/big_endian.hpp"

#include <algorithm>
#include <vector>

namespace ravenemu::n64 {
namespace {

constexpr std::uint32_t rdram_address_mask = 0x00FFFFFE;
constexpr std::uint32_t cartridge_address_mask = 0xFFFFFFFE;
constexpr std::uint32_t length_mask = 0x00FFFFFF;

constexpr std::uint32_t rom_base = 0x10000000;
constexpr std::uint32_t rom_end = 0x1FC00000;

// Un DMA remplit la mémoire par blocs de 128 octets alignés.
constexpr std::uint32_t block_size = 128;

// Durée pendant laquelle un mot écrit par le processeur reste sur le bus. Sur
// console, une relecture le retrouve pendant 130 à 200 cycles.
constexpr Cycles write_duration = 180;

} // namespace

PeripheralInterface::PeripheralInterface(const Rom& rom, SaveMemory& save, DiskDrive* drive, const Rom* firmware, Rdram& rdram, MipsInterface& interrupts,
                                         Scheduler& scheduler) noexcept
    : rom_(rom), save_(save), drive_(drive), firmware_(firmware), rdram_(rdram), interrupts_(interrupts), scheduler_(scheduler) {
    // Le début de la ROM donne ses propres réglages de bus, que la PIF pose au
    // démarrage. Sans cartouche, elle démarre sur la mémoire du lecteur 64DD.
    const auto image = rom_.present() || !firmware_ ? rom_.bytes() : firmware_->bytes();
    if (image.empty()) return;
    auto& domain = domains_[0];
    domain.pulse = image[2];
    domain.latency = image[3];
    domain.page = image[1] & 0x0FU;
    domain.release = (image[1] >> 4U) & 0x03U;
}

std::uint32_t PeripheralInterface::read(std::uint32_t address) const noexcept {
    const auto offset = address & 0x3CU;
    switch (offset) {
    case 0x00: return rdram_address_;
    case 0x04: return cartridge_address_;
    case 0x08:
    case 0x0C: return 0x7F;
    case 0x10:
        return (dma_busy_ ? 1U : 0U) | (write_pending_ ? 2U : 0U) | (interrupts_.pending(RcpInterrupt::peripheral) ? 8U : 0U);
    default: break;
    }
    if (offset > 0x30U) return 0;
    const auto& domain = domains_[offset >= 0x24U ? 1 : 0];
    switch ((offset - 0x14U) & 0x0CU) {
    case 0x00: return domain.latency;
    case 0x04: return domain.pulse;
    case 0x08: return domain.page;
    default: return domain.release;
    }
}

void PeripheralInterface::write(std::uint32_t address, std::uint32_t value) noexcept {
    switch (address & 0x3CU) {
    case 0x00: rdram_address_ = value & rdram_address_mask; break;
    case 0x04: cartridge_address_ = value & cartridge_address_mask; break;
    case 0x08: copy_to_cartridge((value & length_mask) + 1U); break;
    case 0x0C: copy_to_rdram((value & length_mask) + 1U); break;
    case 0x10:
        if ((value & 1U) != 0) {
            dma_busy_ = false;
            write_pending_ = false;
            scheduler_.cancel(Event::cartridge_dma);
            scheduler_.cancel(Event::cartridge_write);
        }
        if ((value & 2U) != 0) interrupts_.clear(RcpInterrupt::peripheral);
        break;
    default: write_domain(address & 0x3CU, value); break;
    }
}

void PeripheralInterface::write_domain(std::uint32_t address, std::uint32_t value) noexcept {
    if (address > 0x30U) return;
    auto& domain = domains_[address >= 0x24U ? 1 : 0];
    switch ((address - 0x14U) & 0x0CU) {
    case 0x00: domain.latency = static_cast<std::uint8_t>(value); break;
    case 0x04: domain.pulse = static_cast<std::uint8_t>(value); break;
    case 0x08: domain.page = value & 0x0FU; break;
    default: domain.release = value & 0x03U; break;
    }
}

std::size_t PeripheralInterface::domain_of(std::uint32_t address) noexcept {
    // Domaine 2 : 0x05000000 (64DD) et 0x08000000 (sauvegarde).
    const bool second = (address >= 0x05000000U && address < 0x06000000U) || (address >= 0x08000000U && address < rom_base);
    return second ? 1 : 0;
}

void PeripheralInterface::read_device(std::uint32_t address, std::span<std::uint8_t> target) noexcept {
    if (drive_answers(address)) {
        drive_->read(address, target);
        return;
    }
    if (save_.present() && SaveMemory::answers(address)) {
        save_.read(address, target);
        return;
    }
    for (std::size_t i = 0; i < target.size(); i += 2) {
        const std::uint32_t at = address + static_cast<std::uint32_t>(i);
        // Sans appareil, le bus garde l'adresse qu'on vient d'y poser.
        auto value = static_cast<std::uint16_t>(at);
        if (at >= rom_base && at < rom_end) value = rom_.read16(at - rom_base);
        else if (firmware_ && at >= firmware_base && at < firmware_end) value = firmware_->read16(at - firmware_base);
        store_big_endian(target.data() + i, value);
    }
}

std::uint32_t PeripheralInterface::read_bus(std::uint32_t address) noexcept {
    if (write_pending_) {
        // Le bus porte encore le mot que le processeur vient d'écrire.
        write_pending_ = false;
        scheduler_.cancel(Event::cartridge_write);
        return written_word_;
    }
    if (drive_answers(address)) return drive_->read_word(address);
    std::array<std::uint8_t, 4> word;
    read_device(address & ~1U, word);
    return load_big_endian<std::uint32_t>(word.data());
}

void PeripheralInterface::write_bus(std::uint32_t address, std::uint32_t value) noexcept {
    if (write_pending_) return; // seule la première écriture compte
    if (SaveMemory::answers(address)) save_.write_word(address, value);
    if (drive_answers(address)) drive_->write_word(address, value);
    written_word_ = value;
    write_pending_ = true;
    scheduler_.after(Event::cartridge_write, write_duration);
}

Cycles PeripheralInterface::duration(std::uint32_t address, std::uint32_t length) const noexcept {
    const auto& domain = domains_[domain_of(address)];
    const std::uint32_t page_bytes = 4U << domain.page;
    const Cycles pages = (length + page_bytes - 1U) / page_bytes;
    const Cycles halfwords = (length + 1U) / 2U;
    const Cycles count = pages * (domain.latency + 1U) + halfwords * (domain.pulse + 1U + domain.release + 1U);
    return rcp_cycles(count);
}

// Une adresse de mémoire non multiple de 8 décale le premier bloc : la console
// lit ses octets, mais n'écrit pas les derniers, autant que le décalage. Une
// longueur impaire n'est respectée que dans ce premier bloc.
void PeripheralInterface::copy_to_rdram(std::uint32_t length) noexcept {
    if (dma_busy_) return;
    const std::uint32_t misalignment = rdram_address_ & 7U;
    if (length >= block_size - 2U - misalignment) length = (length + 1U) & ~1U;
    const Cycles time = duration(cartridge_address_, length);

    std::vector<std::uint8_t> data((static_cast<std::size_t>(length) + 1U) & ~std::size_t{1});
    read_device(cartridge_address_, data);

    const std::uint32_t first = std::min(length, block_size - misalignment);
    const std::uint32_t kept = first > misalignment ? first - misalignment : 0U;
    const std::span<const std::uint8_t> source{data};
    rdram_.copy_in(rdram_address_, source.first(kept));
    if (length > first) rdram_.copy_in(rdram_address_ + first, source.subspan(first, length - first));

    const std::uint32_t written = length > first || first == block_size - misalignment ? length : kept;
    cartridge_address_ = (cartridge_address_ + static_cast<std::uint32_t>(data.size())) & cartridge_address_mask;
    rdram_address_ = ((rdram_address_ + written + 7U) & ~7U) & rdram_address_mask;
    dma_busy_ = true;
    scheduler_.after(Event::cartridge_dma, time);
}

void PeripheralInterface::copy_to_cartridge(std::uint32_t length) noexcept {
    if (dma_busy_) return;
    length = (length + 1U) & ~1U;
    const bool to_save = SaveMemory::answers(cartridge_address_);
    const bool to_drive = drive_answers(cartridge_address_);
    if (to_save || to_drive) {
        std::vector<std::uint8_t> data(length);
        rdram_.copy_out(rdram_address_, data);
        if (to_save) save_.write(cartridge_address_, data);
        else drive_->write(cartridge_address_, data);
    }
    const Cycles time = duration(cartridge_address_, length);
    cartridge_address_ = (cartridge_address_ + length) & cartridge_address_mask;
    rdram_address_ = ((rdram_address_ + length + 7U) & ~7U) & rdram_address_mask;
    dma_busy_ = true;
    scheduler_.after(Event::cartridge_dma, time);
}

void PeripheralInterface::finish_dma() noexcept {
    dma_busy_ = false;
    interrupts_.raise(RcpInterrupt::peripheral);
}

} // namespace ravenemu::n64
