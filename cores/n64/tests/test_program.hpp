#pragma once

#include "machine/machine.hpp"
#include "test_rom.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>

// Une console pour exécuter les petits programmes de test_rom.hpp.
namespace ravenemu::n64::testing {

// Une console prête à exécuter des bouts de programme placés en mémoire.
struct Bench {
    static constexpr std::uint64_t code_address = 0xFFFFFFFF80001000ULL;
    static constexpr std::uint64_t data_address = 0xFFFFFFFF80002000ULL;
    static constexpr std::uint32_t data = 0x2000; // la même, physique

    Machine machine{build_rom()};
    Cpu& cpu = machine.cpu();
    Rdram& ram = machine.rdram();

    // Place `code` et en exécute autant d'instructions, ou `steps`.
    void run(std::initializer_list<std::uint32_t> code, std::size_t steps = 0) {
        auto address = static_cast<std::uint32_t>(code_address) & 0x1FFFFFFFU;
        for (const auto word : code) {
            ram.write<std::uint32_t>(address, word);
            address += 4;
        }
        cpu.jump(code_address);
        const auto count = steps == 0 ? code.size() : steps;
        for (std::size_t i = 0; i < count; ++i) cpu.step();
    }

    [[nodiscard]] std::uint64_t system(unsigned index) { return cpu.system().read(index); }
};

} // namespace ravenemu::n64::testing
