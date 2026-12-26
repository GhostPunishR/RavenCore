#pragma once

#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"
#include "support/big_endian.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// SP (0x04000000) : les deux mémoires de 4 Kio du RSP, ses registres et son DMA.
// Les deux processeurs les voient. Le programme lui-même est exécuté par
// ScalarUnit, par tranches que Event::signal_processor cadence.
namespace ravenemu::n64 {

class SignalProcessor {
public:
    static constexpr std::size_t bank_size = 0x1000;
    static constexpr std::size_t memory_size = bank_size * 2; // DMEM puis IMEM

    SignalProcessor(Rdram& rdram, MipsInterface& interrupts, Scheduler& scheduler) noexcept
        : rdram_(rdram), interrupts_(interrupts), scheduler_(scheduler) {}

    [[nodiscard]] std::span<std::uint8_t, memory_size> memory() noexcept { return memory_; }

    [[nodiscard]] std::uint32_t read_memory(std::uint32_t address) const noexcept;
    void write_memory(std::uint32_t address, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint32_t read(std::uint32_t address) noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    // Vue du programme en cours : DMEM, compteur et arrêt.
    [[nodiscard]] std::span<std::uint8_t, bank_size> data() noexcept { return std::span{memory_}.first<bank_size>(); }
    [[nodiscard]] bool running() const noexcept { return (status_ & halted) == 0; }
    // Lit l'instruction suivante et avance : pendant qu'elle s'exécute, le
    // compteur désigne déjà celle d'après, qu'un saut n'annule pas.
    [[nodiscard]] std::uint32_t fetch() noexcept {
        const auto code = load_big_endian<std::uint32_t>(memory_.data() + bank_size + program_counter_);
        program_counter_ = next_counter_;
        next_counter_ = (next_counter_ + 4U) & counter_mask;
        return code;
    }
    [[nodiscard]] std::uint32_t program_counter() const noexcept { return program_counter_; }
    void jump(std::uint32_t address) noexcept { next_counter_ = address & counter_mask; }
    void finish_instruction() noexcept {
        if ((status_ & single_step) != 0) [[unlikely]] status_ |= halted;
    }
    void reach_break() noexcept;

private:
    static constexpr std::uint32_t counter_mask = 0xFFC;
    static constexpr std::uint32_t halted = 0x001;
    static constexpr std::uint32_t broke = 0x002;
    static constexpr std::uint32_t single_step = 0x020;
    static constexpr std::uint32_t interrupt_on_break = 0x040;
    static constexpr std::uint32_t first_signal = 0x080;

    void write_status(std::uint32_t value) noexcept;
    void run_dma(std::uint32_t length, bool to_rdram) noexcept;

    Rdram& rdram_;
    MipsInterface& interrupts_;
    Scheduler& scheduler_;
    std::array<std::uint8_t, memory_size> memory_{};
    // Adresses écrites pour le prochain transfert, et celles du dernier : seules
    // ces dernières se relisent.
    std::uint32_t next_memory_address_ = 0;
    std::uint32_t next_rdram_address_ = 0;
    std::uint32_t memory_address_ = 0;
    std::uint32_t rdram_address_ = 0;
    std::uint32_t finished_length_ = 0xFF8;
    std::uint32_t status_ = halted;
    std::uint32_t program_counter_ = 0;
    std::uint32_t next_counter_ = 4;
    bool semaphore_ = false;
};

} // namespace ravenemu::n64
