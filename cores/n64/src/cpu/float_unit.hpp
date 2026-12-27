#pragma once

#include "ravenemu/float_arithmetic.hpp"

#include <array>
#include <cstdint>

// Le coprocesseur 1 du VR4300 : 32 registres de 64 bits, ou 16 paires de
// moitiés quand Status.FR est baissé, et le registre de contrôle FCSR.
//
// Le circuit refuse une partie du travail : un opérande ou un résultat
// dénormalisé, un NaN « signalant » ou une conversion hors limites lèvent
// l'exception « opération non réalisée », que le système du jeu traite.
namespace ravenemu::n64 {

class FloatUnit {
public:
    static constexpr std::uint32_t condition = 0x00800000;

    // Status.FR : registres entiers, ou découpés en moitiés.
    void set_full_registers(bool full) noexcept { full_ = full; }

    [[nodiscard]] std::uint32_t read_word(unsigned index) const noexcept;
    void write_word(unsigned index, std::uint32_t value) noexcept;
    [[nodiscard]] std::uint64_t read_double(unsigned index) const noexcept { return registers_[full_ ? index : index & ~1U]; }
    void write_double(unsigned index, std::uint64_t value) noexcept { registers_[full_ ? index : index & ~1U] = value; }

    [[nodiscard]] std::uint32_t read_control(unsigned index) const noexcept;
    // Rendent faux si une exception flottante est à lever.
    [[nodiscard]] bool write_control(unsigned index, std::uint32_t value) noexcept;
    [[nodiscard]] bool execute(std::uint32_t instruction) noexcept;
    // Instruction inexistante : même exception qu'une opération non réalisée.
    [[nodiscard]] bool refuse() noexcept;

    [[nodiscard]] bool condition_met() const noexcept { return (control_ & condition) != 0; }

    template <class Archive>
    void serialize(Archive& archive) { archive(registers_, control_, full_); }

private:
    enum Cause : std::uint32_t { inexact = 1, underflow = 2, overflow = 4, division_by_zero = 8, invalid = 16, unimplemented = 32 };

    template <class F>
    [[nodiscard]] F source(unsigned index) const noexcept;
    template <class F>
    [[nodiscard]] F second(unsigned index) const noexcept;
    template <class F>
    void store(unsigned index, F value) noexcept;

    [[nodiscard]] floating::Rounding rounding() const noexcept { return static_cast<floating::Rounding>(control_ & 3U); }
    [[nodiscard]] bool settle(std::uint32_t causes) noexcept;

    template <class F>
    [[nodiscard]] bool execute_format(std::uint32_t instruction) noexcept;
    template <class F>
    [[nodiscard]] bool arithmetic(std::uint32_t instruction) noexcept;
    template <class F>
    [[nodiscard]] bool unary(std::uint32_t instruction) noexcept;
    template <class F>
    [[nodiscard]] bool deliver(unsigned target, floating::Result<F> result, std::uint32_t causes) noexcept;
    template <class F>
    [[nodiscard]] bool deliver_nan(unsigned target) noexcept;
    template <class F>
    [[nodiscard]] bool compare(std::uint32_t instruction) noexcept;
    template <class F, class Integer>
    [[nodiscard]] bool to_integer(std::uint32_t instruction, floating::Rounding rounding) noexcept;
    template <class F>
    [[nodiscard]] bool change_format(std::uint32_t instruction) noexcept;
    template <class Integer>
    [[nodiscard]] bool execute_integer(std::uint32_t instruction) noexcept;

    std::array<std::uint64_t, 32> registers_{};
    std::uint32_t control_ = 0;
    bool full_ = true;
};

inline std::uint32_t FloatUnit::read_word(unsigned index) const noexcept {
    if (full_ || (index & 1U) == 0) return static_cast<std::uint32_t>(registers_[index]);
    return static_cast<std::uint32_t>(registers_[index & ~1U] >> 32U);
}

inline void FloatUnit::write_word(unsigned index, std::uint32_t value) noexcept {
    if (full_ || (index & 1U) == 0) {
        registers_[index] = (registers_[index] & 0xFFFFFFFF00000000ULL) | value;
    } else {
        auto& pair = registers_[index & ~1U];
        pair = (pair & 0xFFFFFFFFULL) | (static_cast<std::uint64_t>(value) << 32U);
    }
}

} // namespace ravenemu::n64
