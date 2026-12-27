#include "rsp/signal_processor.hpp"

#include <algorithm>

namespace ravenemu::n64 {

namespace {

// Un bloc de 8 octets tous les deux cycles du RCP : une estimation.
constexpr Cycles block_time = rcp_cycles(2);

} // namespace

std::uint32_t SignalProcessor::read_memory(std::uint32_t address) const noexcept {
    return load_big_endian<std::uint32_t>(memory_.data() + (address & 0x1FFCU));
}

void SignalProcessor::write_memory(std::uint32_t address, std::uint32_t value) noexcept {
    store_big_endian(memory_.data() + (address & 0x1FFCU), value);
    if ((address & bank_size) != 0) mark_program(address & 0xFFCU, 4);
}

void SignalProcessor::mark_program(std::uint32_t offset, std::uint32_t bytes) noexcept {
    change_.first = std::min(change_.first, offset / 4U);
    change_.end = std::max(change_.end, (offset + bytes) / 4U);
}

void SignalProcessor::place_boot_program(std::span<const std::uint8_t> bytes) noexcept {
    std::ranges::copy(bytes.first(std::min(bytes.size(), bank_size)), memory_.begin());
}

std::uint32_t SignalProcessor::read(std::uint32_t address) noexcept {
    if ((address & 0x00080000U) != 0) return (address & 4U) == 0 ? program_counter_ : 0U;
    switch (address & 0x1CU) {
    case 0x00: return transfer_.memory_address_after(transfer_.blocks());
    case 0x04: return transfer_.rdram_address_after(transfer_.blocks());
    case 0x08:
    case 0x0C: return finished_length_;
    case 0x10: return status_;
    case 0x1C: {
        // Le lire le prend : la valeur rendue est celle d'avant.
        const bool taken = semaphore_;
        semaphore_ = true;
        return taken ? 1U : 0U;
    }
    default: return 0; // DMA_FULL et DMA_BUSY : la copie est immédiate
    }
}

std::uint32_t SignalProcessor::read_from_program(std::uint32_t address) noexcept {
    const std::uint32_t index = address & 0x1CU;
    // Un programme qui a lu que le DMA est libre en voit les adresses finales.
    if (index >= 0x10U && index <= 0x18U) transfer_.followed = false;
    if (index > 0x04U || !transfer_.followed) return read(address);
    const auto done = static_cast<std::uint32_t>(std::min<Cycles>((scheduler_.now - transfer_.start) / block_time, transfer_.blocks()));
    return index == 0 ? transfer_.memory_address_after(done) : transfer_.rdram_address_after(done);
}

void SignalProcessor::write(std::uint32_t address, std::uint32_t value) noexcept {
    if ((address & 0x00080000U) != 0) {
        if ((address & 4U) == 0) {
            program_counter_ = value & counter_mask;
            next_counter_ = (value + 4U) & counter_mask;
        }
        return;
    }
    switch (address & 0x1CU) {
    case 0x00: next_memory_address_ = value & 0x1FF8U; break;
    case 0x04: next_rdram_address_ = value & 0x00FFFFF8U; break;
    case 0x08: run_dma(value, false); break;
    case 0x0C: run_dma(value, true); break;
    case 0x10: write_status(value); break;
    case 0x1C: semaphore_ = false; break;
    default: break;
    }
}

void SignalProcessor::write_status(std::uint32_t value) noexcept {
    const auto change = [&](unsigned clear_bit, std::uint32_t flag) {
        const bool clear = ((value >> clear_bit) & 1U) != 0;
        const bool set = ((value >> (clear_bit + 1U)) & 1U) != 0;
        if (clear == set) return;
        status_ = set ? status_ | flag : status_ & ~flag;
    };
    const bool was_running = running();
    change(0, halted);
    if (!was_running && running()) scheduler_.after(Event::signal_processor, rcp_cycles(1));
    if ((value & 0x04U) != 0) status_ &= ~broke;
    const bool clear_interrupt = (value & 0x08U) != 0;
    const bool set_interrupt = (value & 0x10U) != 0;
    if (clear_interrupt && !set_interrupt) interrupts_.clear(RcpInterrupt::signal_processor);
    if (set_interrupt && !clear_interrupt) interrupts_.raise(RcpInterrupt::signal_processor);
    change(5, single_step);
    change(7, interrupt_on_break);
    for (unsigned signal = 0; signal < 8; ++signal) change(9 + signal * 2U, first_signal << signal);
}

void SignalProcessor::reach_break() noexcept {
    status_ |= halted | broke;
    if ((status_ & interrupt_on_break) != 0) interrupts_.raise(RcpInterrupt::signal_processor);
}

// Copie `count + 1` rangées de `length + 1` octets, arrondis à 8. Côté RSP,
// l'adresse tourne dans sa banque de 4 Kio ; côté RDRAM, `skip` octets sont
// sautés entre deux rangées.
void SignalProcessor::run_dma(std::uint32_t length, bool to_rdram) noexcept {
    transfer_ = {next_memory_address_, next_rdram_address_, ((length >> 3U) & 0x1FFU) + 1U, ((length >> 12U) & 0xFFU) + 1U,
                 (length >> 20U) & 0xFF8U, scheduler_.now, true};
    const std::uint32_t bank = transfer_.memory_address & 0x1000U;
    std::uint32_t offset = transfer_.memory_address & 0xFF8U;
    std::uint32_t rdram_address = transfer_.rdram_address;
    for (std::uint32_t row = 0; row < transfer_.rows; ++row) {
        for (std::uint32_t left = transfer_.row_blocks * 8U; left != 0;) {
            // D'une traite jusqu'au bout de la banque, ou de la carte de la RDRAM.
            const std::uint32_t bytes = std::min({left, static_cast<std::uint32_t>(bank_size) - offset, 0x01000000U - rdram_address});
            const std::span<std::uint8_t> part{memory_.data() + (bank | offset), bytes};
            if (to_rdram) rdram_.copy_in(rdram_address, part);
            else rdram_.copy_out(rdram_address, part);
            if (!to_rdram && bank != 0) mark_program(offset, bytes);
            offset = (offset + bytes) & 0xFF8U;
            rdram_address = (rdram_address + bytes) & 0x00FFFFF8U;
            left -= bytes;
        }
        rdram_address = (rdram_address + transfer_.skip) & 0x00FFFFF8U;
    }
    finished_length_ = (transfer_.skip << 20U) | 0xFF8U;
}

std::uint32_t SignalProcessor::Transfer::memory_address_after(std::uint32_t done) const noexcept {
    return (memory_address & 0x1000U) | ((memory_address + done * 8U) & 0xFF8U);
}

std::uint32_t SignalProcessor::Transfer::rdram_address_after(std::uint32_t done) const noexcept {
    // Rien n'est sauté après la dernière rangée.
    const std::uint32_t skips = rows == 0 ? 0 : std::min(done / row_blocks, rows - 1U);
    return (rdram_address + done * 8U + skips * skip) & 0x00FFFFF8U;
}

} // namespace ravenemu::n64
