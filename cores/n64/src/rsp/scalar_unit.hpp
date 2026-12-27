#pragma once

#include "ppu/display_processor.hpp"
#include "rsp/signal_processor.hpp"
#include "rsp/vector_unit.hpp"

#include <array>
#include <cstdint>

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
    void execute(std::uint32_t code) noexcept;
    void execute_special(std::uint32_t code) noexcept;
    void execute_system(std::uint32_t code) noexcept;
    void execute_vector_move(std::uint32_t code) noexcept;
    void branch(bool taken, std::uint32_t code) noexcept;
    void jump(std::uint32_t address) noexcept;
    [[nodiscard]] std::uint32_t link() const noexcept;
    template <class T>
    [[nodiscard]] T load(std::uint32_t address) const noexcept;
    template <class T>
    void store(std::uint32_t address, std::uint32_t value) noexcept;

    SignalProcessor& signal_;
    DisplayProcessor& display_;
    VectorUnit vectors_;
    std::array<std::uint32_t, 32> registers_{};
};

} // namespace ravenemu::n64
