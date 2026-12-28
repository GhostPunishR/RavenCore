#pragma once

#include "cpu/processor.hpp"
#include "cpu/recompiler/recompiler.hpp"
#include "kernel/process_memory.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

// Un processeur et sa mémoire, sans noyau : une page de code, quatre de données.
// Un appel système arrête le programme.
namespace ravenemu::n3ds::testing {

class RecompiledMachine final : private SystemCallHandler {
public:
    static constexpr std::uint32_t code = 0x0010'0000;
    static constexpr std::uint32_t code_size = 2 * page_size;
    static constexpr std::uint32_t data = 0x0020'0000;
    static constexpr std::uint32_t data_size = 4 * page_size;

    explicit RecompiledMachine(bool recompiled) {
        Program program;
        program.code = {code, code_size, {}};
        program.data = {data, data_size, {}};
        program.stack_size = page_size;
        program.application_memory = 0x0400'0000;
        memory.load(program);
        if (recompiled) recompiler_ = recompiler::Recompiler::create(memory, processor.layout());
        processor.recompile_with(recompiler_.get());
    }

    [[nodiscard]] bool recompiles() const noexcept { return recompiler_ != nullptr; }

    // Remplace le code, comme le ferait un module chargé en route.
    void write_code(std::span<const std::uint32_t> words, Access access = Access::read_execute) {
        memory.protect(code, code_size, Access::read_write);
        space.write_bytes(code, {reinterpret_cast<const std::uint8_t*>(words.data()), words.size_bytes()});
        memory.protect(code, code_size, access);
    }
    void start(const Thread& thread) {
        stopped = false;
        fault.clear();
        executed = 0;
        processor.load(thread);
    }
    // Exécute une tranche. Rend faux quand le programme s'est arrêté.
    bool run(std::uint32_t cycles) {
        if (stopped) return false;
        try {
            executed += processor.run(cycles);
        } catch (const std::runtime_error& error) {
            executed += processor.executed();
            fault = error.what();
            stopped = true;
        }
        return !stopped;
    }
    [[nodiscard]] std::vector<std::uint8_t> data_bytes() const {
        std::vector<std::uint8_t> bytes(data_size);
        space.read_bytes(data, bytes);
        return bytes;
    }

    PhysicalMemory physical;
    AddressSpace space;
    ProcessMemory memory{physical, space};
    Processor processor{space, *this};
    std::string fault;
    std::uint64_t executed{};
    bool stopped{};

private:
    void system_call(Processor& caller, std::uint32_t) override {
        stopped = true;
        caller.stop();
    }

    std::unique_ptr<recompiler::Recompiler> recompiler_;
};

} // namespace ravenemu::n3ds::testing
