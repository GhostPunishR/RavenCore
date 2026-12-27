#pragma once

#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"
#include "support/big_endian.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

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

    [[nodiscard]] std::span<const std::uint8_t, memory_size> memory() const noexcept { return memory_; }

    [[nodiscard]] std::uint32_t read_memory(std::uint32_t address) const noexcept;
    void write_memory(std::uint32_t address, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint32_t read(std::uint32_t address) noexcept;
    // Lecture par le programme du RSP lui-même : il voit avancer les adresses
    // de son DMA, et des programmes les suivent pour commencer avant la fin.
    [[nodiscard]] std::uint32_t read_from_program(std::uint32_t address) noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    // Vue du programme en cours : DMEM, compteur et arrêt.
    [[nodiscard]] std::span<std::uint8_t, bank_size> data() noexcept { return std::span{memory_}.first<bank_size>(); }
    [[nodiscard]] bool running() const noexcept { return (status_ & halted) == 0; }
    // L'instruction à exécuter et celle qui la suivra, qu'un saut n'annule pas.
    static constexpr std::uint32_t counter_mask = 0xFFC;
    [[nodiscard]] std::uint32_t program_counter() const noexcept { return program_counter_; }
    [[nodiscard]] std::uint32_t next_counter() const noexcept { return next_counter_; }
    void set_counters(std::uint32_t current, std::uint32_t next) noexcept {
        program_counter_ = current;
        next_counter_ = next;
    }
    // Après une instruction : faux si le programme s'arrête là. Un calcul
    // vectoriel ne peut l'arrêter qu'en mode pas à pas.
    [[nodiscard]] bool finish_instruction() noexcept {
        if ((status_ & (halted | single_step)) == 0) [[likely]] return true;
        status_ |= halted;
        return false;
    }
    [[nodiscard]] bool stops_at_each_step() const noexcept { return (status_ & single_step) != 0; }
    void reach_break() noexcept;

    // Les mots de l'IMEM écrits depuis le dernier appel à programme_read.
    struct ProgramChange {
        std::uint32_t first = bank_size / 4U;
        std::uint32_t end = 0;
    };
    [[nodiscard]] bool program_changed() const noexcept { return change_.first < change_.end; }
    [[nodiscard]] ProgramChange take_program_change() noexcept { return std::exchange(change_, {}); }
    [[nodiscard]] std::uint32_t instruction(std::uint32_t index) const noexcept {
        return load_big_endian<std::uint32_t>(memory_.data() + bank_size + index * 4U);
    }
    // Le début du programme de la cartouche, que la PIF laisse en DMEM.
    void place_boot_program(std::span<const std::uint8_t> bytes) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(memory_, next_memory_address_, next_rdram_address_, transfer_, finished_length_, status_, program_counter_, next_counter_, semaphore_);
        archive.require((program_counter_ & ~counter_mask) == 0 && (next_counter_ & ~counter_mask) == 0);
        if constexpr (Archive::loading) change_ = whole_program;
    }

private:
    static constexpr ProgramChange whole_program{0, bank_size / 4U};
    static constexpr std::uint32_t halted = 0x001;
    static constexpr std::uint32_t broke = 0x002;
    static constexpr std::uint32_t single_step = 0x020;
    static constexpr std::uint32_t interrupt_on_break = 0x040;
    static constexpr std::uint32_t first_signal = 0x080;

    void write_status(std::uint32_t value) noexcept;
    void mark_program(std::uint32_t offset, std::uint32_t bytes) noexcept;
    void run_dma(std::uint32_t length, bool to_rdram) noexcept;

    Rdram& rdram_;
    MipsInterface& interrupts_;
    Scheduler& scheduler_;
    std::array<std::uint8_t, memory_size> memory_{};
    // Adresses écrites pour le prochain transfert ; seules celles du dernier se
    // relisent.
    std::uint32_t next_memory_address_ = 0;
    std::uint32_t next_rdram_address_ = 0;
    struct Transfer {
        std::uint32_t memory_address = 0;
        std::uint32_t rdram_address = 0;
        std::uint32_t row_blocks = 1; // blocs de 8 octets par rangée
        std::uint32_t rows = 0;
        std::uint32_t skip = 0; // octets sautés entre deux rangées
        Cycles start = 0;
        bool followed = false; // le programme n'a pas encore demandé s'il est fini

        [[nodiscard]] constexpr std::uint32_t blocks() const noexcept { return row_blocks * rows; }
        // Les adresses après `done` blocs.
        [[nodiscard]] std::uint32_t memory_address_after(std::uint32_t done) const noexcept;
        [[nodiscard]] std::uint32_t rdram_address_after(std::uint32_t done) const noexcept;

        template <class Archive>
        void serialize(Archive& archive) {
            archive(memory_address, rdram_address, row_blocks, rows, skip, start, followed);
            archive.require(row_blocks != 0 && row_blocks <= 512 && rows <= 256);
        }
    } transfer_;
    std::uint32_t finished_length_ = 0xFF8;
    std::uint32_t status_ = halted;
    std::uint32_t program_counter_ = 0;
    std::uint32_t next_counter_ = 4;
    ProgramChange change_ = whole_program;
    bool semaphore_ = false;
};

} // namespace ravenemu::n64
