#pragma once

#include "cpu/float_unit.hpp"
#include "cpu/recompiler/recompiler.hpp"
#include "kernel/thread.hpp"
#include "memory/address_space.hpp"

#include "arm/cpu.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

// Un cœur de l'ARM11 MPCore en mode utilisateur : les instructions du programme,
// sa VFP et ses appels système, que le noyau émulé exécute.
namespace ravenemu::n3ds {

class Processor;

class SystemCallHandler {
public:
    virtual ~SystemCallHandler() = default;
    virtual void system_call(Processor& processor, std::uint32_t number) = 0;
};

// Le programme s'est arrêté de lui-même ou sur une faute : il ne reprendra pas.
class ProgramStopped : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Processor {
public:
    // Durée d'un appel système en plus de son instruction. C'est un ordre de grandeur
    // et non une mesure : sans elle, le noyau serait instantané.
    static constexpr std::uint32_t system_call_cycles = 200;

    Processor(AddressSpace& space, SystemCallHandler& system) noexcept : bus_{space, system, *this}, cpu_{bus_} {}
    Processor(const Processor&) = delete;
    Processor& operator=(const Processor&) = delete;

    // Exécute le fil présent pendant `cycles`, à un par instruction, plus la durée
    // des appels système. Rend les cycles passés, qui peuvent dépasser d'un appel ;
    // `stop` y met fin après l'instruction en cours.
    std::uint32_t run(std::uint32_t cycles) {
        executed_ = 0;
        limit_ = cycles;
        // Entre deux tranches, l'autre processeur ou un service ont pu écrire à
        // l'adresse réservée par un LDREX.
        cpu_.clear_exclusive();
        if (recompiler_ != nullptr) run_recompiled();
        else interpret();
        return executed_;
    }
    // Recompile le programme au lieu de l'interpréter ; nul pour tout interpréter.
    // Les résultats sont les mêmes, à l'instruction près.
    void recompile_with(recompiler::Recompiler* recompiler) noexcept { recompiler_ = recompiler; }
    [[nodiscard]] recompiler::Layout layout() const noexcept;
    void stop() noexcept { limit_ = 0; }
    [[nodiscard]] std::uint32_t executed() const noexcept { return executed_; }

    void load(const Thread& thread) noexcept {
        cpu_.regs = thread.registers;
        cpu_.jump(thread.pc, thread.registers.thumb);
        cpu_.clear_exclusive();
        floats_ = thread.floats;
        local_storage_ = thread.local_storage;
    }
    void store(Thread& thread) const noexcept {
        thread.registers = cpu_.regs;
        thread.pc = cpu_.pc();
        thread.floats = floats_;
    }

    [[nodiscard]] arm::Registers& registers() noexcept { return cpu_.regs; }
    // Adresse de l'instruction en cours : celle qu'accuse une faute.
    [[nodiscard]] std::uint32_t instruction_address() const noexcept { return cpu_.instruction_address(); }

private:
    void run_recompiled();
    void interpret() {
        cpu_.run(false, [this] { return ++executed_ < limit_; });
    }
    void interpret_one() {
        cpu_.run(false, [this] {
            ++executed_;
            return false;
        });
    }

    struct Bus {
        AddressSpace& space;
        SystemCallHandler& system;
        Processor& processor;

        std::uint32_t code16(std::uint32_t address) { return space.fetch<std::uint16_t>(address); }
        std::uint32_t code32(std::uint32_t address) { return space.fetch<std::uint32_t>(address); }
        std::uint32_t read8(std::uint32_t address) { return space.read<std::uint8_t>(address); }
        std::uint32_t read16(std::uint32_t address) { return space.read<std::uint16_t>(address); }
        std::uint32_t read32(std::uint32_t address) { return space.read<std::uint32_t>(address); }
        void write8(std::uint32_t address, std::uint32_t value) { space.write(address, static_cast<std::uint8_t>(value)); }
        void write16(std::uint32_t address, std::uint32_t value) { space.write(address, static_cast<std::uint16_t>(value)); }
        void write32(std::uint32_t address, std::uint32_t value) { space.write(address, value); }
        void internal(int) noexcept {}
        void refill(std::uint32_t, bool) noexcept {}
        void end_slice() noexcept { processor.stop(); }

        // CP15 : l'adresse de la mémoire locale du fil. Les barrières mémoire
        // n'ont rien à faire : un seul fil s'exécute à la fois.
        std::optional<std::uint32_t> coprocessor_read(arm::CoprocessorAccess access) noexcept {
            if (access.coprocessor == 15 && access.crn == 13 && access.crm == 0 && access.opcode2 == 3)
                return processor.local_storage_;
            return std::nullopt;
        }
        bool coprocessor_write(arm::CoprocessorAccess access, std::uint32_t) noexcept {
            return access.coprocessor == 15 && access.crn == 7;
        }
        bool float_instruction(arm::Registers& regs, std::uint32_t opcode) { return processor.floats_.execute(opcode, regs, *this); }
        bool software_interrupt(std::uint32_t number, bool) {
            system.system_call(processor, number & 0xffU);
            processor.executed_ += system_call_cycles;
            return true;
        }
        bool undefined_instruction(std::uint32_t) { throw ProgramStopped("Instruction inconnue."); }
    };

    Bus bus_;
    arm::Cpu<arm::Architecture::armv6k, Bus> cpu_;
    FloatUnit floats_;
    std::uint32_t local_storage_{};
    std::uint32_t executed_{};
    std::uint32_t limit_{};
    recompiler::Recompiler* recompiler_{};
};

} // namespace ravenemu::n3ds
