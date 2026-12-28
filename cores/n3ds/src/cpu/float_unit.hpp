#pragma once

#include "arm/registers.hpp"

#include <array>
#include <cstdint>

// La VFP11 de l'ARM11, coprocesseurs 10 (simple) et 11 (double) : 32 registres
// de 32 bits, vus aussi par paires comme 16 doubles, et le registre FPSCR.
// Écrit d'après GBATEK (« ARM Vector Floating-point Unit ») et le manuel de
// référence de l'architecture ARM (DDI 0100I, partie C).
//
// Le résultat est toujours celui de la norme, dénormalisés compris : la console
// confie ces derniers à un programme de son système. Aucune exception flottante
// n'interrompt le programme : seuls ses drapeaux cumulés se lèvent.
namespace ravenemu::n3ds {

class FloatUnit {
public:
    // Réglages d'un fil neuf : dénormalisés ramenés à zéro, NaN par défaut.
    static constexpr std::uint32_t flush_to_zero = 1U << 24U;
    static constexpr std::uint32_t default_nan = 1U << 25U;

    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(words_, control_);
        archive.require((control_ & ~control_mask) == 0);
    }

    // Exécute une instruction des coprocesseurs 10 et 11. Rend false si elle
    // n'existe pas. `Memory` : read32 et write32.
    template <class Memory>
    bool execute(std::uint32_t opcode, arm::Registers& regs, Memory& memory) {
        if (((opcode >> 25U) & 7U) == 7U)
            return ((opcode >> 4U) & 1U) == 0 ? compute(opcode) : move_register(opcode, regs);
        if (((opcode >> 21U) & 15U) == 2U) return move_pair(opcode, regs);
        return transfer(opcode, regs, memory);
    }

    [[nodiscard]] std::uint32_t word(unsigned index) const noexcept { return words_[index]; }
    void set_word(unsigned index, std::uint32_t value) noexcept { words_[index] = value; }
    [[nodiscard]] std::uint32_t control() const noexcept { return control_; }
    void set_control(std::uint32_t value) noexcept { control_ = value & control_mask; }
    // Une instruction calcule sur plusieurs registres de suite : ancien mode de la VFP.
    [[nodiscard]] bool uses_vectors() const noexcept { return (control_ & (7U << 16U)) != 0; }

    // Pour le code recompilé, qui lit et écrit les registres sur place.
    [[nodiscard]] const void* words_place() const noexcept { return words_.data(); }
    [[nodiscard]] const void* control_place() const noexcept { return &control_; }

private:
    static constexpr std::uint32_t control_mask = 0xf3f7'9f9fU;

    bool compute(std::uint32_t opcode) noexcept;
    bool move_register(std::uint32_t opcode, arm::Registers& regs) noexcept;
    bool move_pair(std::uint32_t opcode, arm::Registers& regs) noexcept;
    template <class Memory>
    bool transfer(std::uint32_t opcode, arm::Registers& regs, Memory& memory);

    template <class F>
    bool compute_format(std::uint32_t opcode) noexcept;
    template <class F>
    F arithmetic(std::uint32_t operation, F destination, F left, F right) noexcept;
    template <class F>
    bool extension(std::uint32_t opcode) noexcept;
    template <class F>
    void compare(F left, F right, bool strict) noexcept;
    template <class F>
    void to_integer(unsigned target, F value, bool is_signed, bool truncate) noexcept;
    template <class F>
    void from_integer(unsigned target, std::uint32_t value, bool is_signed) noexcept;

    // Opérations de la norme, avec les réglages du FPSCR.
    template <class F>
    F add(F left, F right) noexcept;
    template <class F>
    F multiply(F left, F right) noexcept;
    template <class F>
    F divide(F left, F right) noexcept;
    template <class F>
    F square_root(F value) noexcept;
    template <class F, class Source>
    F convert(Source value) noexcept;
    template <class F, class Operation>
    F round(Operation operation) noexcept;
    template <class F>
    F flushed(F value) noexcept;
    template <class F>
    F propagate_nan(F left, F right) noexcept;
    template <class F>
    F invalid() noexcept;

    template <class F>
    [[nodiscard]] F load(unsigned index) const noexcept;
    template <class F>
    void store(unsigned index, F value) noexcept;

    alignas(8) std::array<std::uint32_t, 32> words_{};
    std::uint32_t control_{};
};

// FLDS, FLDD, FSTS, FSTD : un registre, à un décalage. FLDM, FSTM : une suite, à
// partir de la base, qui avance (IA) ou recule (DB). La forme X compte un mot de
// plus, que rien n'écrit.
template <class Memory>
bool FloatUnit::transfer(std::uint32_t opcode, arm::Registers& regs, Memory& memory) {
    const auto pre = ((opcode >> 24U) & 1U) != 0;
    const auto up = ((opcode >> 23U) & 1U) != 0;
    const auto write_back = ((opcode >> 21U) & 1U) != 0;
    const auto is_double = ((opcode >> 8U) & 1U) != 0;
    const auto single = pre && !write_back;
    const auto rn = (opcode >> 16U) & 15U;
    const auto low_bit = (opcode >> 22U) & 1U;
    if ((!single && pre == up) || (is_double && low_bit != 0) || (write_back && rn == 15)) return false;
    const auto offset = (opcode & 0xffU) * 4U;
    auto count = opcode & 0xffU;
    if (single) count = is_double ? 2U : 1U;
    else if (is_double) count &= ~1U;
    const auto first = ((opcode >> 11U) & 0x1eU) | low_bit;
    if (count == 0 || first + count > words_.size()) return false;
    const auto base = regs.r[rn];
    const auto target = up ? base + offset : base - offset;
    auto address = (pre ? target : base) & ~3U;
    const auto load = ((opcode >> 20U) & 1U) != 0;
    for (auto index = first; index < first + count; ++index, address += 4U) {
        if (load) words_[index] = static_cast<std::uint32_t>(memory.read32(address));
        else memory.write32(address, words_[index]);
    }
    if (write_back) regs.r[rn] = target;
    return true;
}

} // namespace ravenemu::n3ds
