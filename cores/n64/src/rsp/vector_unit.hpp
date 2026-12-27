#pragma once

#include "rsp/vector_state.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

// Unité vectorielle du RSP (son COP2) : 32 registres de huit voies, un
// accumulateur de 48 bits par voie et trois registres de drapeaux.
namespace ravenemu::n64 {

class VectorUnit {
public:
    static constexpr std::size_t data_size = 0x1000;
    using Data = std::span<std::uint8_t, data_size>;

    // Instruction de calcul, dont la fonction vient de find_handler.
    void execute(VectorHandler handler, std::uint32_t code) noexcept { handler(state_, VectorCode{code}); }
    void execute(std::uint32_t code) noexcept { execute(find_handler(VectorCode{code}), code); }
    // LWC2 et SWC2, par sorte d'accès (vector_memory.hpp) ; `base` est le
    // registre scalaire d'adresse.
    static constexpr unsigned access_count = 12;
    template <unsigned access>
    void load(std::uint32_t code, std::uint32_t base, Data data) noexcept;
    template <unsigned access>
    void store(std::uint32_t code, std::uint32_t base, Data data) const noexcept;

    // MFC2, MTC2, CFC2 et CTC2.
    [[nodiscard]] std::uint32_t read_element(unsigned index, unsigned byte) const noexcept;
    void write_element(unsigned index, unsigned byte, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint32_t read_flags(unsigned index) const noexcept;
    void write_flags(unsigned index, std::uint32_t value) noexcept;

    [[nodiscard]] const VectorRegister& vector(unsigned index) const noexcept { return state_.registers[index]; }
    void set_vector(unsigned index, const Lanes& lanes) noexcept { state_.registers[index].lanes = lanes; }

    template <class Archive>
    void serialize(Archive& archive) { archive(state_); }

private:
    VectorState state_;
};

} // namespace ravenemu::n64
