#pragma once

#include "ppu/display_processor.hpp"
#include "rsp/program_step.hpp"
#include "rsp/signal_processor.hpp"
#include "rsp/vector_unit.hpp"

#include <array>
#include <cstdint>
#include <utility>

// Unité scalaire du RSP : un MIPS de 32 bits sans multiplication, sans
// exception et sans mémoire virtuelle. Il lit son programme dans l'IMEM, ses
// données dans la DMEM, et pilote le reste du RCP par son COP0.
namespace ravenemu::n64 {

class ScalarUnit {
public:
    ScalarUnit(SignalProcessor& signal, DisplayProcessor& display) noexcept : signal_(signal), display_(display) {}

    // Exécute `count` instructions, ou moins si le programme s'arrête.
    void run(std::uint32_t count) noexcept;

    [[nodiscard]] std::uint32_t reg(unsigned index) const noexcept { return registers_[index]; }
    void set_reg(unsigned index, std::uint32_t value) noexcept {
        registers_[index] = value;
        registers_[0] = 0;
    }
    [[nodiscard]] VectorUnit& vectors() noexcept { return vectors_; }

    template <class Archive>
    void serialize(Archive& archive) { archive(vectors_, registers_); }

private:
    // Redécode ce qui a été écrit dans l'IMEM.
    void decode_changes() noexcept;
    [[nodiscard]] static ProgramStep decode(std::uint32_t code) noexcept;

    // Une fonction par code : `opcode`, ou `function` pour les instructions
    // SPECIAL, est connu à la compilation, et il ne reste que son cas.
    template <unsigned opcode>
    [[nodiscard]] std::uint32_t execute(std::uint32_t code, std::uint32_t following) noexcept;
    template <unsigned function>
    [[nodiscard]] std::uint32_t execute_special(std::uint32_t code, std::uint32_t following) noexcept;
    template <unsigned... opcode>
    [[nodiscard]] static constexpr std::array<ScalarHandler, 64> make_handlers(std::integer_sequence<unsigned, opcode...>) noexcept;
    template <unsigned... function>
    [[nodiscard]] static constexpr std::array<ScalarHandler, 64> make_special_handlers(std::integer_sequence<unsigned, function...>) noexcept;
    // LWC2 par sorte d'accès, puis SWC2.
    template <unsigned... access>
    [[nodiscard]] static constexpr std::array<ScalarHandler, 64> make_vector_memory_handlers(std::integer_sequence<unsigned, access...>) noexcept;
    void execute_system(std::uint32_t code) noexcept;
    void execute_vector_move(std::uint32_t code) noexcept;
    template <class T>
    [[nodiscard]] T load(std::uint32_t address) const noexcept;
    template <class T>
    void store(std::uint32_t address, std::uint32_t value) noexcept;

    SignalProcessor& signal_;
    DisplayProcessor& display_;
    VectorUnit vectors_;
    std::array<std::uint32_t, 32> registers_{};
    std::array<ProgramStep, SignalProcessor::bank_size / 4U> program_{}; // l'IMEM décodée
};

} // namespace ravenemu::n64
