#pragma once

#include "cpu/exceptions.hpp"
#include "cpu/tlb.hpp"
#include "interrupts/interrupt_pins.hpp"
#include "machine/scheduler.hpp"

#include <cstdint>

// Le coprocesseur 0 du VR4300 : état du processeur, exceptions, compteur et TLB.
namespace ravenemu::n64 {

enum class Mode : std::uint8_t { kernel, supervisor, user };

class SystemControl {
public:
    enum Register : unsigned {
        index = 0, random = 1, entry_low0 = 2, entry_low1 = 3, context = 4, page_mask = 5, wired = 6, bad_address = 8,
        count = 9, entry_high = 10, compare = 11, status = 12, cause = 13, exception_pc = 14, revision = 15, config = 16,
        load_linked = 17, watch_low = 18, watch_high = 19, extended_context = 20, parity = 26, cache_error = 27,
        tag_low = 28, tag_high = 29, error_pc = 30
    };

    static constexpr std::uint32_t interrupt_enable = 0x00000001;
    static constexpr std::uint32_t exception_level = 0x00000002;
    static constexpr std::uint32_t error_level = 0x00000004;
    static constexpr std::uint32_t boot_vectors = 0x00400000;
    static constexpr std::uint32_t full_float_registers = 0x04000000;

    // Durée moyenne d'une instruction. Le VR4300 en termine au mieux une par
    // cycle, mais attend souvent la mémoire : deux cycles, un pas de Count, est
    // la moyenne retenue tant que les caches ne sont pas émulés.
    static constexpr Cycles instruction_cycles = 2;

    SystemControl(InterruptPins& pins, Scheduler& scheduler) noexcept : pins_(pins), scheduler_(scheduler) { refresh(); }

    [[nodiscard]] Tlb& tlb() noexcept { return tlb_; }

    // Lecture de 64 bits ; MFC0 n'en garde que 32, étendus.
    [[nodiscard]] std::uint64_t read(unsigned number) const noexcept;
    void write(unsigned number, std::uint64_t value) noexcept;

    [[nodiscard]] std::uint32_t status_bits() const noexcept { return status_; }
    [[nodiscard]] Mode mode() const noexcept { return mode_; }
    [[nodiscard]] bool wide_addresses() const noexcept { return wide_addresses_; }
    [[nodiscard]] bool wide_instructions() const noexcept { return mode_ == Mode::kernel || wide_addresses_; }
    [[nodiscard]] bool full_floats() const noexcept { return (status_ & full_float_registers) != 0; }
    [[nodiscard]] bool coprocessor_usable(unsigned number) const noexcept {
        return ((status_ >> (28U + number)) & 1U) != 0 || (number == 0 && mode_ == Mode::kernel);
    }
    [[nodiscard]] std::uint8_t address_space() const noexcept { return static_cast<std::uint8_t>(entry_high_); }
    [[nodiscard]] bool interrupt_ready() const noexcept { return (pins_.pending & accepted_pins_) != 0; }
    // Change à chaque écriture qui peut modifier une traduction d'adresse.
    [[nodiscard]] std::uint32_t translation_version() const noexcept { return translation_version_; }

    void reach_compare() noexcept;
    void set_load_linked(std::uint32_t physical) noexcept { load_linked_ = physical >> 4U; }
    void record_address(std::uint64_t address, bool translation) noexcept;

    // Entre dans une exception et rend l'adresse de son gestionnaire.
    // `refill` : l'adresse n'était dans aucune entrée du TLB.
    [[nodiscard]] std::uint64_t enter(Exception code, std::uint64_t pc, bool delay_slot, bool refill, unsigned coprocessor) noexcept;
    // ERET : rend l'adresse où reprendre.
    [[nodiscard]] std::uint64_t leave() noexcept;

    void tlb_read() noexcept;
    void tlb_write(bool random_entry) noexcept;
    void tlb_probe() noexcept { index_ = tlb_.probe(entry_high_); }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(tlb_, index_, entry_low0_, entry_low1_, context_, page_mask_, wired_, bad_address_, entry_high_, compare_, status_, cause_);
        archive(exception_pc_, config_, load_linked_, watch_low_, watch_high_, extended_context_, parity_, tag_low_, error_pc_, last_written_);
        archive(count_origin_, random_origin_);
        if constexpr (Archive::loading) refresh();
    }

private:
    void refresh() noexcept;
    void schedule_compare() noexcept;
    [[nodiscard]] std::uint32_t counter() const noexcept;
    [[nodiscard]] std::uint32_t random_index() const noexcept;

    InterruptPins& pins_;
    Scheduler& scheduler_;
    Tlb tlb_;

    std::uint32_t index_ = 0;
    std::uint32_t entry_low0_ = 0;
    std::uint32_t entry_low1_ = 0;
    std::uint64_t context_ = 0x007FFFF0; // comme BadVAddr, tout à un à l'allumage
    std::uint32_t page_mask_ = 0;
    std::uint32_t wired_ = 0;
    std::uint64_t bad_address_ = 0xFFFFFFFFFFFFFFFFULL;
    std::uint64_t entry_high_ = 0;
    std::uint32_t compare_ = 0;
    std::uint32_t status_ = 0x34000000;
    // Sans le champ IP, que tient InterruptPins. Une console allumée y a ces bits.
    std::uint32_t cause_ = 0xB000007C;
    std::uint64_t exception_pc_ = 0xFFFFFFFFFFFFFFFFULL;
    std::uint32_t config_ = 0x7006E463;
    std::uint32_t load_linked_ = 0xFFFFFFFF;
    std::uint32_t watch_low_ = 0;
    std::uint32_t watch_high_ = 0;
    std::uint64_t extended_context_ = 0;
    std::uint32_t parity_ = 0;
    std::uint32_t tag_low_ = 0;
    std::uint64_t error_pc_ = 0xFFFFFFFFFFFFFFFFULL;
    std::uint64_t last_written_ = 0; // ce que rend un registre inexistant

    Cycles count_origin_ = 0;  // date à laquelle Count valait zéro (modulo 2^64)
    Cycles random_origin_ = 0; // date de la dernière écriture de Wired
    std::uint32_t translation_version_ = 0;

    Mode mode_ = Mode::kernel;
    bool wide_addresses_ = false;
    std::uint8_t accepted_pins_ = 0;
};

} // namespace ravenemu::n64
