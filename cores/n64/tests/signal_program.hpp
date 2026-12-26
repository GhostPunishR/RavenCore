#pragma once

#include "test_program.hpp"

#include "interrupts/interrupt_pins.hpp"
#include "rsp/scalar_unit.hpp"

#include <initializer_list>

// Le RSP seul, avec de quoi écrire ses instructions vectorielles.
namespace ravenemu::n64::testing {

namespace mips {

constexpr std::uint32_t halt = 0x0000000D; // BREAK
constexpr std::uint32_t mtc2(unsigned rt, unsigned vs, unsigned byte) { return 0x48800000U | (rt << 16U) | (vs << 11U) | (byte << 7U); }
constexpr std::uint32_t mfc2(unsigned rt, unsigned vs, unsigned byte) { return 0x48000000U | (rt << 16U) | (vs << 11U) | (byte << 7U); }
constexpr std::uint32_t ctc2(unsigned rt, unsigned index) { return 0x48C00000U | (rt << 16U) | (index << 11U); }
constexpr std::uint32_t cfc2(unsigned rt, unsigned index) { return 0x48400000U | (rt << 16U) | (index << 11U); }
constexpr std::uint32_t vector(unsigned function, unsigned vd, unsigned vs, unsigned vt, unsigned element = 0) {
    return 0x4A000000U | (element << 21U) | (vt << 16U) | (vs << 11U) | (vd << 6U) | function;
}
// Accès vectoriel : 0x32 pour lire, 0x3A pour écrire ; `offset` compte en unités de l'accès.
constexpr std::uint32_t vector_access(unsigned code, unsigned kind, unsigned vt, unsigned element, unsigned base, int offset = 0) {
    return (code << 26U) | (base << 21U) | (vt << 16U) | (kind << 11U) | (element << 7U) | (static_cast<std::uint32_t>(offset) & 0x7FU);
}

} // namespace mips

struct SignalBench {
    Scheduler scheduler;
    InterruptPins pins;
    MipsInterface interrupts{pins};
    Rdram ram{Rdram::standard_size};
    SignalProcessor signal{ram, interrupts, scheduler};
    DisplayProcessor display{ram, signal.memory(), interrupts, scheduler};
    ScalarUnit unit{signal, display};
    VectorUnit& vectors = unit.vectors();

    [[nodiscard]] std::uint32_t data(std::uint32_t address) const { return signal.read_memory(address); }
    void set_data(std::uint32_t address, std::uint32_t value) { signal.write_memory(address, value); }
    // La DMEM contient alors à chaque octet son adresse, sur 8 bits.
    void number_data() {
        for (std::uint32_t at = 0; at < 0x1000; at += 4) set_data(at, 0x00010203U + (at & 0xFFU) * 0x01010101U);
    }

    // Place `code` au début de l'IMEM, suivi d'un BREAK, et l'exécute.
    void run(std::initializer_list<std::uint32_t> code, std::uint32_t steps = 1000) {
        std::uint32_t at = 0x1000;
        for (const auto word : code) {
            set_data(at, word);
            at += 4;
        }
        set_data(at, mips::halt);
        start(0);
        unit.run(steps);
    }
    void start(std::uint32_t address) {
        signal.write(0x04080000, address);
        signal.write(0x04040010, 0x5); // ni arrêt, ni BREAK
    }
};

} // namespace ravenemu::n64::testing
