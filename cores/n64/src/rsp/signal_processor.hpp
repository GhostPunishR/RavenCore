#pragma once

#include "interrupts/mips_interface.hpp"
#include "memory/rdram.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// SP (0x04000000) : les deux mémoires de 4 Kio du RSP, ses registres et son DMA.
// Le processeur du RSP lui-même n'est pas encore émulé : il reste à l'arrêt,
// comme à l'allumage, et un programme qu'on lui confie n'est pas exécuté.
namespace ravenemu::n64 {

class SignalProcessor {
public:
    static constexpr std::size_t bank_size = 0x1000;
    static constexpr std::size_t memory_size = bank_size * 2; // DMEM puis IMEM

    SignalProcessor(Rdram& rdram, MipsInterface& interrupts) noexcept : rdram_(rdram), interrupts_(interrupts) {}

    [[nodiscard]] std::span<std::uint8_t, memory_size> memory() noexcept { return memory_; }

    [[nodiscard]] std::uint32_t read_memory(std::uint32_t address) const noexcept;
    void write_memory(std::uint32_t address, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint32_t read(std::uint32_t address) noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

private:
    static constexpr std::uint32_t halted = 0x001;
    static constexpr std::uint32_t broke = 0x002;
    static constexpr std::uint32_t single_step = 0x020;
    static constexpr std::uint32_t interrupt_on_break = 0x040;
    static constexpr std::uint32_t first_signal = 0x080;

    void write_status(std::uint32_t value) noexcept;
    void run_dma(std::uint32_t length, bool to_rdram) noexcept;

    Rdram& rdram_;
    MipsInterface& interrupts_;
    std::array<std::uint8_t, memory_size> memory_{};
    std::uint32_t memory_address_ = 0;
    std::uint32_t rdram_address_ = 0;
    std::uint32_t finished_length_ = 0xFF8;
    std::uint32_t status_ = halted;
    std::uint32_t program_counter_ = 0;
    bool semaphore_ = false;
};

} // namespace ravenemu::n64
