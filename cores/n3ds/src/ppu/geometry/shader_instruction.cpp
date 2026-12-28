#include "ppu/geometry/shader_instruction.hpp"

namespace ravenemu::n3ds {

namespace {

using Operation = ShaderOperation;

constexpr std::uint8_t field(std::uint32_t word, unsigned begin, unsigned size) noexcept {
    return static_cast<std::uint8_t>(word >> begin & ((1U << size) - 1U));
}

// Un descripteur range ses composantes de la plus haute à la plus basse.
void describe(ShaderInstruction& instruction, std::uint32_t descriptor) noexcept {
    for (unsigned component = 0; component < 4; ++component)
        instruction.mask = static_cast<std::uint8_t>(instruction.mask | (descriptor >> (3U - component) & 1U) << component);
    for (unsigned number = 0; number < 3; ++number) {
        auto& source = instruction.sources[number];
        const auto bits = descriptor >> (4U + 9U * number);
        source.negated = (bits & 1U) != 0;
        for (unsigned component = 0; component < 4; ++component) source.swizzle[component] = field(bits, 7U - 2U * component, 2);
    }
}

// Opérandes de format 1 : la source longue, seule à désigner une constante, est la
// première, ou la seconde quand l'opération est inversée.
void operands(ShaderInstruction& instruction, std::uint32_t word, bool inverted) noexcept {
    auto& [first, second, third] = instruction.sources;
    first.index = inverted ? field(word, 14, 5) : field(word, 12, 7);
    second.index = inverted ? field(word, 7, 7) : field(word, 7, 5);
    (inverted ? second : first).relative = field(word, 19, 2);
    instruction.destination = field(word, 21, 5);
}

void multiply_add(ShaderInstruction& instruction, std::uint32_t word, bool inverted) noexcept {
    auto& [first, second, third] = instruction.sources;
    instruction.operation = Operation::multiply_add;
    first.index = field(word, 17, 5);
    second.index = inverted ? field(word, 12, 5) : field(word, 10, 7);
    third.index = inverted ? field(word, 5, 7) : field(word, 5, 5);
    (inverted ? third : second).relative = field(word, 22, 2);
    instruction.destination = field(word, 24, 5);
}

constexpr Operation operation_of(std::uint32_t code) noexcept {
    constexpr std::array<Operation, 0x30> table{
        Operation::add, Operation::dot3, Operation::dot4, Operation::dot_homogeneous, Operation::distance, Operation::exp2,
        Operation::log2, Operation::light, Operation::multiply, Operation::greater_equal, Operation::less, Operation::floor,
        Operation::maximum, Operation::minimum, Operation::reciprocal, Operation::reciprocal_root,
        Operation::nop, Operation::nop, Operation::move_address, Operation::move, Operation::nop, Operation::nop,
        Operation::nop, Operation::nop, Operation::dot_homogeneous, Operation::distance, Operation::greater_equal, Operation::less,
        Operation::nop, Operation::nop, Operation::nop, Operation::nop,
        Operation::break_loop, Operation::nop, Operation::end, Operation::break_condition, Operation::call, Operation::call_condition,
        Operation::call_uniform, Operation::if_uniform, Operation::if_condition, Operation::loop, Operation::emit, Operation::set_emit,
        Operation::jump_condition, Operation::jump_uniform, Operation::compare, Operation::compare,
    };
    return table[code];
}

} // namespace

ShaderInstruction decode_shader_instruction(std::uint32_t word, const std::array<std::uint32_t, 128>& descriptors) noexcept {
    ShaderInstruction instruction;
    const auto code = word >> 26U;
    if (code >= 0x30) {
        describe(instruction, descriptors[word & 31U]);
        multiply_add(instruction, word, code < 0x38);
        return instruction;
    }
    instruction.operation = operation_of(code);
    if (code < 0x20 || code >= 0x2e) {
        describe(instruction, descriptors[word & 127U]);
        operands(instruction, word, code >= 0x18 && code < 0x20);
        // Le numéro de destination d'une comparaison est celui des deux opérateurs.
        instruction.comparisons = {field(word, 24, 3), field(word, 21, 3)};
        return instruction;
    }
    instruction.length = field(word, 0, 8);
    instruction.target = static_cast<std::uint16_t>(word >> 10U & 0xfffU);
    instruction.condition = field(word, 22, 2);
    instruction.expected = {field(word, 25, 1) != 0, field(word, 24, 1) != 0};
    instruction.uniform = field(word, 22, 4);
    instruction.vertex = field(word, 24, 2);
    instruction.emits_primitive = field(word, 23, 1) != 0;
    instruction.reversed = field(word, 22, 1) != 0;
    return instruction;
}

} // namespace ravenemu::n3ds
