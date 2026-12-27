#pragma once

#include <array>
#include <cstdint>

// Chaque instruction du VR4300 a un numéro : son code, ou, pour les trois codes
// qui en regroupent d'autres, celui de l'instruction dans son groupe.
namespace ravenemu::n64 {

inline constexpr unsigned instruction_count = 192;

[[nodiscard]] constexpr unsigned special(unsigned function) noexcept { return 64U + function; }
[[nodiscard]] constexpr unsigned register_immediate(unsigned code) noexcept { return 128U + code; }
[[nodiscard]] constexpr unsigned float_format(unsigned format) noexcept { return 160U + format; }

struct InstructionGroup {
    std::uint8_t first; // numéro de sa première instruction
    std::uint8_t shift; // champ qui les distingue
    std::uint8_t mask;
};

inline constexpr auto instruction_groups = [] {
    std::array<InstructionGroup, 64> groups{};
    for (std::uint8_t code = 0; code < groups.size(); ++code) groups[code] = {code, 0, 0};
    groups[0x00] = {special(0), 0, 63};
    groups[0x01] = {register_immediate(0), 16, 31};
    groups[0x11] = {float_format(0), 21, 31};
    return groups;
}();

[[nodiscard]] constexpr unsigned instruction_index(std::uint32_t op) noexcept {
    const auto& group = instruction_groups[op >> 26U];
    return group.first + ((op >> group.shift) & group.mask);
}

enum class InstructionKind : std::uint8_t {
    computation,      // ne touche qu'aux registres, et n'échoue jamais
    wide_computation, // de même, mais refusée hors du noyau (64 bits)
    branch,
    float_branch,
    memory,           // lecture ou écriture d'une donnée alignée
    wide_memory,
    float_memory,
    floating,
    other
};

[[nodiscard]] constexpr InstructionKind instruction_kind(unsigned index) noexcept {
    switch (index) {
    case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x0E: case 0x0F:
    case special(0x00): case special(0x02): case special(0x03): case special(0x04): case special(0x06): case special(0x07):
    case special(0x0F): case special(0x10): case special(0x11): case special(0x12): case special(0x13):
    case special(0x18): case special(0x19): case special(0x1A): case special(0x1B):
    case special(0x21): case special(0x23): case special(0x24): case special(0x25): case special(0x26): case special(0x27):
    case special(0x2A): case special(0x2B): return InstructionKind::computation;
    case 0x19:
    case special(0x14): case special(0x16): case special(0x17): case special(0x1C): case special(0x1D): case special(0x1E): case special(0x1F):
    case special(0x2D): case special(0x2F): case special(0x38): case special(0x3A): case special(0x3B): case special(0x3C):
    case special(0x3E): case special(0x3F): return InstructionKind::wide_computation;
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x14: case 0x15: case 0x16: case 0x17:
    case special(0x08): case special(0x09):
    case register_immediate(0x00): case register_immediate(0x01): case register_immediate(0x02): case register_immediate(0x03):
    case register_immediate(0x10): case register_immediate(0x11): case register_immediate(0x12): case register_immediate(0x13):
        return InstructionKind::branch;
    case float_format(0x08): return InstructionKind::float_branch;
    case 0x20: case 0x21: case 0x23: case 0x24: case 0x25: case 0x28: case 0x29: case 0x2B: return InstructionKind::memory;
    case 0x27: case 0x37: case 0x3F: return InstructionKind::wide_memory;
    case 0x31: case 0x35: case 0x39: case 0x3D: return InstructionKind::float_memory;
    default: return index >= float_format(0) ? InstructionKind::floating : InstructionKind::other;
    }
}

} // namespace ravenemu::n64
