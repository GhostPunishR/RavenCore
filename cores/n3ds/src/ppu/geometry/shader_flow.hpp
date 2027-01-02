#pragma once

#include "ppu/geometry/shader_instruction.hpp"

#include <array>
#include <cstdint>

// Déroulement d'un programme du processeur graphique : blocs ouverts par les appels, les
// conditions et les boucles (GBATEK, « 3DS GPU Shader Instruction Set »).
namespace ravenemu::n3ds {

// Pour chacune des quatre boucles : tours en plus du premier, départ et pas du compteur.
using LoopSettings = std::array<std::array<std::uint8_t, 3>, 4>;

class ShaderFlow {
public:
    // Les blocs ouverts sont oubliés au départ de chaque programme.
    void restart() noexcept { calls_.count = conditions_.count = loops_.count = 0; }

    // Adresse suivante une fois fermés les blocs qui se terminent ici.
    [[nodiscard]] std::uint32_t close_blocks(std::uint32_t next, std::uint32_t target, std::int32_t& counter) noexcept {
        if (calls_.end() != next && conditions_.end() != next && loops_.end() != next) return target;
        return close(next, target, counter);
    }
    // Adresse suivante d'une instruction de déroulement ; `taken` : sa condition est remplie.
    [[nodiscard]] std::uint32_t branch(const ShaderInstruction& instruction, std::uint32_t next, bool taken, const LoopSettings& settings,
                                       std::int32_t& counter) noexcept;

private:
    static constexpr std::uint32_t none = UINT32_MAX;

    // Pile du matériel : au-delà de sa profondeur, elle oublie le plus ancien.
    template <std::uint32_t Depth>
    struct Stack {
        struct Entry {
            std::uint32_t end{none};      // l'instruction qui suit le bloc
            std::uint32_t resume{};
            std::uint32_t remaining{};
            std::int32_t step{};
        };
        std::array<Entry, Depth> entries{};
        std::uint32_t position{}, count{};

        [[nodiscard]] Entry& top() noexcept { return entries[position]; }
        [[nodiscard]] std::uint32_t end() const noexcept { return count != 0 ? entries[position].end : none; }
        void push(const Entry& entry) noexcept {
            position = (position + 1U) % Depth;
            entries[position] = entry;
            if (count < Depth) ++count;
        }
        void pop() noexcept {
            position = (position + Depth - 1U) % Depth;
            --count;
        }
    };

    [[nodiscard]] std::uint32_t close(std::uint32_t next, std::uint32_t target, std::int32_t& counter) noexcept;

    Stack<4> calls_;
    Stack<8> conditions_;
    Stack<4> loops_;
};

} // namespace ravenemu::n3ds
