#include "rsp/signal_processor.hpp"

namespace ravenemu::n64 {

std::uint32_t SignalProcessor::read_memory(std::uint32_t address) const noexcept {
    return load_big_endian<std::uint32_t>(memory_.data() + (address & 0x1FFCU));
}

void SignalProcessor::write_memory(std::uint32_t address, std::uint32_t value) noexcept {
    store_big_endian(memory_.data() + (address & 0x1FFCU), value);
}

std::uint32_t SignalProcessor::read(std::uint32_t address) noexcept {
    if ((address & 0x00080000U) != 0) return (address & 4U) == 0 ? program_counter_ : 0U;
    switch (address & 0x1CU) {
    case 0x00: return memory_address_;
    case 0x04: return rdram_address_;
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
    const std::uint32_t row_bytes = (length & 0xFF8U) + 8U;
    const std::uint32_t rows = ((length >> 12U) & 0xFFU) + 1U;
    const std::uint32_t skip = (length >> 20U) & 0xFF8U;
    const std::uint32_t bank = next_memory_address_ & 0x1000U;
    std::uint32_t offset = next_memory_address_ & 0xFF8U;
    rdram_address_ = next_rdram_address_;
    for (std::uint32_t row = 0; row < rows; ++row) {
        for (std::uint32_t i = 0; i < row_bytes; i += 8) {
            const std::span<std::uint8_t> cell{memory_.data() + (bank | offset), 8};
            if (to_rdram) rdram_.copy_in(rdram_address_, cell);
            else rdram_.copy_out(rdram_address_, cell);
            offset = (offset + 8U) & 0xFF8U;
            rdram_address_ = (rdram_address_ + 8U) & 0x00FFFFF8U;
        }
        if (row + 1U < rows) rdram_address_ = (rdram_address_ + skip) & 0x00FFFFF8U;
    }
    memory_address_ = bank | offset;
    finished_length_ = (skip << 20U) | 0xFF8U;
}

} // namespace ravenemu::n64
