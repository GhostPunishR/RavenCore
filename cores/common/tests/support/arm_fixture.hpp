#pragma once

#include "arm/cpu.hpp"

#include "check.hpp"

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <vector>

// Banc d'essai du CPU ARM commun : une mémoire factice de 64 Kio et un
// processeur, qui exécute un petit programme jusqu'à sa boucle finale `b .`.
namespace ravenemu::arm::testing {

using ravenemu::testing::check;

inline constexpr std::uint32_t arm_code = 0x1000;
inline constexpr std::uint32_t thumb_code = 0x2000;
inline constexpr std::uint32_t data = 0x8000;

struct CoprocessorWrite {
    CoprocessorAccess access;
    std::uint32_t value;
};

struct SoftwareInterrupt {
    std::uint32_t comment;
    bool thumb;
};

// Bus factice : un cycle par accès, plus les cycles internes signalés.
class FakeBus {
public:
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
    long cycles = 0;
    bool has_cp15 = false;
    bool hle_swi = false;
    bool unaligned = false;  // l'ARMv6 donne ses adresses telles quelles
    int ended_slices = 0;
    std::vector<CoprocessorWrite> cp_writes;
    std::vector<SoftwareInterrupt> swis;

    [[nodiscard]] std::uint32_t peek(std::uint32_t address, unsigned size) const {
        std::uint32_t value = 0;
        for (unsigned index = 0; index < size; ++index)
            value |= std::uint32_t{memory[(address + index) & 0xffffU]} << (8U * index);
        return value;
    }
    void poke(std::uint32_t address, std::uint32_t value, unsigned size) {
        for (unsigned index = 0; index < size; ++index)
            memory[(address + index) & 0xffffU] = static_cast<std::uint8_t>(value >> (8U * index));
    }

    std::uint32_t code16(std::uint32_t address) { return access(address, 2); }
    std::uint32_t code32(std::uint32_t address) { return access(address, 4); }
    std::uint32_t read8(std::uint32_t address) { return access(address, 1); }
    std::uint32_t read16(std::uint32_t address) {
        check(unaligned || (address & 1U) == 0, "lecture de 16 bits non alignée par le CPU");
        return access(address, 2);
    }
    std::uint32_t read32(std::uint32_t address) {
        check(unaligned || (address & 3U) == 0, "lecture de 32 bits non alignée par le CPU");
        return access(address, 4);
    }
    void write8(std::uint32_t address, std::uint32_t value) { store(address, value, 1); }
    void write16(std::uint32_t address, std::uint32_t value) {
        check(unaligned || (address & 1U) == 0, "écriture de 16 bits non alignée par le CPU");
        store(address, value, 2);
    }
    void write32(std::uint32_t address, std::uint32_t value) {
        check(unaligned || (address & 3U) == 0, "écriture de 32 bits non alignée par le CPU");
        store(address, value, 4);
    }
    void internal(int count) { cycles += count; }
    // Rechargement du pipeline : deux lectures de code à la cible.
    void refill(std::uint32_t, bool) { cycles += 2; }
    void end_slice() { ++ended_slices; }
    std::optional<std::uint32_t> coprocessor_read(CoprocessorAccess access) {
        if (!has_cp15 || access.coprocessor != 15) return std::nullopt;
        return 0x4105'9461U;  // identifiant de l'ARM946E-S
    }
    bool coprocessor_write(CoprocessorAccess access, std::uint32_t value) {
        if (!has_cp15 || access.coprocessor != 15) return false;
        cp_writes.push_back({access, value});
        return true;
    }
    bool software_interrupt(std::uint32_t comment, bool thumb) {
        swis.push_back({comment, thumb});
        return hle_swi;
    }

private:
    std::uint32_t access(std::uint32_t address, unsigned size) {
        ++cycles;
        return peek(address, size);
    }
    void store(std::uint32_t address, std::uint32_t value, unsigned size) {
        ++cycles;
        poke(address, value, size);
    }
};

template <Architecture Arch>
class Fixture {
public:
    static constexpr bool armv5 = Arch != Architecture::armv4t;

    Fixture() {
        bus.unaligned = Arch == Architecture::armv6k;
        bus.poke(data, 0xa493'8211U, 4);
        bus.poke(data + 4, 0x0bad'f00dU, 4);
        cpu.reset();
    }
    void arm(std::initializer_list<std::uint32_t> code, std::uint32_t at = arm_code) {
        load_arm(at, code);
        cpu.jump(at, false);
    }
    void thumb(std::initializer_list<std::uint16_t> code, std::uint32_t at = thumb_code) {
        load_thumb(at, code);
        cpu.jump(at, true);
    }
    void load_arm(std::uint32_t at, std::initializer_list<std::uint32_t> code) {
        for (const auto word : code) {
            bus.poke(at, word, 4);
            at += 4;
        }
    }
    void load_thumb(std::uint32_t at, std::initializer_list<std::uint16_t> code) {
        for (const auto half : code) {
            bus.poke(at, half, 2);
            at += 2;
        }
    }
    // Jusqu'à `b .` : PC ne bouge plus après une instruction.
    void run() {
        for (int step = 0; step < 1000; ++step) {
            const auto pc = cpu.pc();
            cpu.step();
            if (cpu.pc() == pc) return;
        }
        throw std::runtime_error("programme de test sans boucle finale");
    }
    [[nodiscard]] std::uint32_t r(unsigned index) const { return cpu.regs.r[index]; }
    [[nodiscard]] std::uint32_t word(std::uint32_t address) const { return bus.peek(address, 4); }
    // Passe en mode système, IRQ permises : l'état de départ des tests d'exceptions.
    void system_mode() {
        cpu.regs.switch_mode(mode::system);
        cpu.regs.irq_disabled = false;
    }

    FakeBus bus;
    Cpu<Arch, FakeBus> cpu{bus};
};

} // namespace ravenemu::arm::testing
