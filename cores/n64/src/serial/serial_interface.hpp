#pragma once

#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"
#include "serial/peripheral_chip.hpp"

#include <cstdint>

// SI (0x04800000) : copie les 64 octets de la PIF vers la mémoire et retour.
namespace ravenemu::n64 {

class SerialInterface {
public:
    SerialInterface(Rdram& rdram, PeripheralChip& chip, MipsInterface& interrupts, Scheduler& scheduler) noexcept
        : rdram_(rdram), chip_(chip), interrupts_(interrupts), scheduler_(scheduler) {}

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    // Accès directs du processeur à la RAM de la PIF, par mots de 32 bits.
    [[nodiscard]] std::uint32_t read_chip(std::uint32_t address) noexcept;
    void write_chip(std::uint32_t address, std::uint32_t value) noexcept;

    void finish_dma() noexcept;

    template <class Archive>
    void serialize(Archive& archive) { archive(rdram_address_, busy_); }

private:
    // Un échange passe par une ligne série lente. Ordre de grandeur, faute de
    // mesure publiée : une centaine de microsecondes par sens.
    static constexpr Cycles dma_duration = cpu_frequency / 10'000;

    void start_dma() noexcept;

    Rdram& rdram_;
    PeripheralChip& chip_;
    MipsInterface& interrupts_;
    Scheduler& scheduler_;
    std::uint32_t rdram_address_ = 0;
    bool busy_ = false;
};

} // namespace ravenemu::n64
