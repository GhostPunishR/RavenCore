#include "ppu/geometry/shader_flow.hpp"

namespace ravenemu::n3ds {

std::uint32_t ShaderFlow::close(std::uint32_t next, std::uint32_t target, std::int32_t& counter) noexcept {
    // Chaque pile se compare à l'adresse d'origine ; la boucle l'emporte sur la
    // condition, elle-même sur l'appel, et tous sur un saut.
    auto result = target;
    for (auto address = next; calls_.end() == address; calls_.pop()) result = address = calls_.top().resume;
    if (conditions_.end() == next) {
        result = conditions_.top().resume;
        conditions_.pop();
    }
    if (loops_.end() == next) {
        auto& loop = loops_.top();
        counter += loop.step;
        if (loop.remaining-- == 0) loops_.pop();
        else result = loop.resume;
    }
    return result;
}

std::uint32_t ShaderFlow::branch(const ShaderInstruction& instruction, std::uint32_t next, bool taken, const LoopSettings& settings,
                                 std::int32_t& counter) noexcept {
    using Operation = ShaderOperation;
    const std::uint32_t target = instruction.target;
    switch (instruction.operation) {
    case Operation::call:
    case Operation::call_condition:
    case Operation::call_uniform:
        if (!taken) return close_blocks(next, next, counter);
        calls_.push({.end = target + instruction.length, .resume = next});
        return target;
    case Operation::if_uniform:
    case Operation::if_condition:
        if (!taken) return target;
        conditions_.push({.end = target, .resume = target + instruction.length});
        return next;
    case Operation::loop: {
        const auto& [count, first, step] = settings[instruction.uniform & 3U];
        counter = first;
        loops_.push({.end = target + 1U, .resume = next, .remaining = count, .step = step});
        return next;
    }
    case Operation::break_loop:
    case Operation::break_condition: {
        if (!taken || loops_.count == 0) return close_blocks(next, next, counter);
        const auto end = loops_.end();
        loops_.pop();
        return end;
    }
    case Operation::jump_condition:
    case Operation::jump_uniform: return close_blocks(next, taken ? target : next, counter);
    default: return close_blocks(next, next, counter);
    }
}

} // namespace ravenemu::n3ds
