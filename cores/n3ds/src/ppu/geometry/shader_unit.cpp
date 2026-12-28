#include "ppu/geometry/shader_unit.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ravenemu::n3ds {

namespace {

using Operation = ShaderOperation;

constexpr float infinity = std::numeric_limits<float>::infinity();

// Zéro l'emporte sur l'infini, mais pas sur un NaN.
[[nodiscard]] inline float product(float a, float b) noexcept {
    const auto result = a * b;
    if (result != result) [[unlikely]]
        return a == a && b == b ? 0.0F : result;
    return result;
}

// Ces deux-là rendent leur second opérande dès qu'une comparaison échoue, donc aussi
// quand l'un des deux est un NaN.
[[nodiscard]] inline float larger(float a, float b) noexcept { return a > b ? a : b; }
[[nodiscard]] inline float smaller(float a, float b) noexcept { return a < b ? a : b; }

template <class Function>
[[nodiscard]] inline Vector4 each(Function&& function) noexcept {
    return {function(0U), function(1U), function(2U), function(3U)};
}
[[nodiscard]] constexpr Vector4 all(float value) noexcept { return {value, value, value, value}; }

// Il n'y a pas de zéro négatif : l'inverse de zéro est toujours l'infini positif.
[[nodiscard]] float reciprocal(float value) noexcept { return value == 0.0F ? infinity : 1.0F / value; }
[[nodiscard]] float reciprocal_root(float value) noexcept { return value == 0.0F ? infinity : 1.0F / std::sqrt(value); }

[[nodiscard]] bool compared(std::uint8_t comparison, float a, float b) noexcept {
    switch (comparison) {
    case 0: return a == b;
    case 1: return a != b;
    case 2: return a < b;
    case 3: return a <= b;
    case 4: return a > b;
    case 5: return a >= b;
    default: return true;
    }
}

} // namespace

ShaderUnit::ShaderUnit() : decoded_(code_size) {}

void ShaderUnit::write_code(std::uint32_t index, std::uint32_t word) noexcept {
    index %= code_size;
    if (code_[index] == word) return;
    code_[index] = word;
    decoded_[index].generation = 0;
}

void ShaderUnit::write_descriptor(std::uint32_t index, std::uint32_t word) noexcept {
    index %= static_cast<std::uint32_t>(descriptors_.size());
    if (descriptors_[index] == word) return;
    descriptors_[index] = word;
    // N'importe quelle instruction a pu s'en servir.
    if (++generation_ == 0) forget_code();
}

void ShaderUnit::forget_code() noexcept {
    for (auto& decoded : decoded_) decoded.generation = 0;
    generation_ = 1;
}

const ShaderInstruction& ShaderUnit::fetch(std::uint32_t address) {
    auto& decoded = decoded_[address];
    if (decoded.generation != generation_) [[unlikely]] {
        decoded.instruction = decode_shader_instruction(code_[address], descriptors_);
        decoded.generation = generation_;
    }
    return decoded.instruction;
}

Vector4 ShaderUnit::read(const ShaderInstruction::Source& source) const noexcept {
    std::uint32_t index = source.index;
    // Seules les constantes s'adressent avec un décalage.
    if (source.relative != 0 && index >= first_constant) {
        index += static_cast<std::uint32_t>(offsets_[source.relative]);
        if (index - first_constant >= constant_count) return {};
    }
    const auto& raw = registers_[index];
    if (source.negated) return each([&](unsigned component) { return -raw[source.swizzle[component]]; });
    return each([&](unsigned component) { return raw[source.swizzle[component]]; });
}

void ShaderUnit::calculate(const ShaderInstruction& instruction) noexcept {
    const auto a = read(instruction.sources[0]);
    const auto b = read(instruction.sources[1]);
    Vector4 result{};
    switch (instruction.operation) {
    case Operation::add: result = each([&](unsigned i) { return a[i] + b[i]; }); break;
    case Operation::multiply: result = each([&](unsigned i) { return product(a[i], b[i]); }); break;
    case Operation::multiply_add: {
        const auto c = read(instruction.sources[2]);
        result = each([&](unsigned i) { return product(a[i], b[i]) + c[i]; });
        break;
    }
    case Operation::dot3: result = all(product(a[0], b[0]) + product(a[1], b[1]) + product(a[2], b[2])); break;
    case Operation::dot4: result = all(product(a[0], b[0]) + product(a[1], b[1]) + product(a[2], b[2]) + product(a[3], b[3])); break;
    case Operation::dot_homogeneous: result = all(product(a[0], b[0]) + product(a[1], b[1]) + product(a[2], b[2]) + b[3]); break;
    case Operation::distance: result = {1.0F, product(a[1], b[1]), a[2], b[3]}; break;
    case Operation::move: result = a; break;
    case Operation::maximum: result = each([&](unsigned i) { return larger(a[i], b[i]); }); break;
    case Operation::minimum: result = each([&](unsigned i) { return smaller(a[i], b[i]); }); break;
    case Operation::greater_equal: result = each([&](unsigned i) { return a[i] >= b[i] ? 1.0F : 0.0F; }); break;
    case Operation::less: result = each([&](unsigned i) { return a[i] < b[i] ? 1.0F : 0.0F; }); break;
    case Operation::floor: result = each([&](unsigned i) { return std::floor(a[i]); }); break;
    case Operation::exp2: result = all(std::exp2(a[0])); break;
    case Operation::log2: result = all(std::log2(a[0])); break;
    case Operation::reciprocal: result = all(reciprocal(a[0])); break;
    case Operation::reciprocal_root: result = all(reciprocal_root(a[0])); break;
    case Operation::light: {
        constexpr float limit = 127.99609375F;  // 0x7fff / 0x100
        result = {larger(a[0], 0.0F), std::clamp(a[1], -limit, limit), 0.0F, larger(a[3], 0.0F)};
        break;
    }
    default: return;
    }
    auto& destination = instruction.destination < first_temporary ? outputs_[instruction.destination] : registers_[instruction.destination];
    for (unsigned component = 0; component < 4; ++component)
        if ((instruction.mask >> component & 1U) != 0) destination[component] = result[component];
}

void ShaderUnit::move_address(const ShaderInstruction& instruction) noexcept {
    const auto value = read(instruction.sources[0]);
    // Les constantes tiennent sur sept bits : au-delà, l'accès sort de toute façon.
    for (unsigned component = 0; component < 2; ++component)
        if ((instruction.mask >> component & 1U) != 0)
            offsets_[1U + component] = value[component] == value[component] ? static_cast<std::int32_t>(std::clamp(value[component], -512.0F, 512.0F)) : 0;
}

void ShaderUnit::compare(const ShaderInstruction& instruction) noexcept {
    const auto a = read(instruction.sources[0]);
    const auto b = read(instruction.sources[1]);
    for (unsigned component = 0; component < 2; ++component)
        flags_[component] = compared(instruction.comparisons[component], a[component], b[component]);
}

bool ShaderUnit::condition(const ShaderInstruction& instruction) const noexcept {
    const bool x = flags_[0] == instruction.expected[0];
    const bool y = flags_[1] == instruction.expected[1];
    switch (instruction.condition) {
    case 0: return x || y;
    case 1: return x && y;
    case 2: return x;
    default: return y;
    }
}

std::uint32_t ShaderUnit::close_blocks(std::uint32_t next, std::uint32_t target) noexcept {
    if (calls_.end() != next && conditions_.end() != next && loops_.end() != next) return target;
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
        offsets_[3] += loop.step;
        if (loop.remaining-- == 0) loops_.pop();
        else result = loop.resume;
    }
    return result;
}

std::uint32_t ShaderUnit::branch(const ShaderInstruction& instruction, std::uint32_t next) noexcept {
    const auto uniform = (booleans >> instruction.uniform & 1U) != 0;
    const std::uint32_t target = instruction.target;
    const auto call = [&](bool taken) {
        if (!taken) return close_blocks(next, next);
        calls_.push({.end = target + instruction.length, .resume = next});
        return target;
    };
    const auto choose = [&](bool taken) {
        if (!taken) return target;
        conditions_.push({.end = target, .resume = target + instruction.length});
        return next;
    };
    const auto leave = [&](bool taken) {
        if (!taken || loops_.count == 0) return close_blocks(next, next);
        const auto end = loops_.end();
        loops_.pop();
        return end;
    };
    switch (instruction.operation) {
    case Operation::call: return call(true);
    case Operation::call_condition: return call(condition(instruction));
    case Operation::call_uniform: return call(uniform);
    case Operation::if_uniform: return choose(uniform);
    case Operation::if_condition: return choose(condition(instruction));
    case Operation::loop: {
        const auto& [count, first, step] = integers[instruction.uniform & 3U];
        offsets_[3] = first;
        loops_.push({.end = target + 1U, .resume = next, .remaining = count, .step = step});
        return next;
    }
    case Operation::break_loop: return leave(true);
    case Operation::break_condition: return leave(condition(instruction));
    case Operation::jump_condition: return close_blocks(next, condition(instruction) ? target : next);
    case Operation::jump_uniform: return close_blocks(next, uniform != ((instruction.length & 1U) != 0) ? target : next);
    default: return close_blocks(next, next);
    }
}

std::uint32_t ShaderUnit::run(std::uint32_t entry, std::uint32_t limit, EmissionTarget* target) {
    calls_ = {};
    conditions_ = {};
    loops_ = {};
    Emission emission;
    auto address = entry;
    for (std::uint32_t done = 0; done < limit; ++done) {
        if (address >= code_size) return done;
        const auto& instruction = fetch(address);
        const auto next = address + 1U;
        switch (instruction.operation) {
        case Operation::end: return done + 1U;
        case Operation::move_address: move_address(instruction); break;
        case Operation::compare: compare(instruction); break;
        case Operation::emit:
            if (target != nullptr) target->emit(outputs_, emission);
            break;
        case Operation::set_emit:
            emission = {instruction.vertex, instruction.emits_primitive, instruction.reversed};
            break;
        default:
            if (instruction.operation < Operation::move_address || instruction.operation == Operation::move ||
                instruction.operation == Operation::multiply_add) {
                calculate(instruction);
                break;
            }
            address = branch(instruction, next);
            continue;
        }
        address = close_blocks(next, next);
    }
    return limit;
}

} // namespace ravenemu::n3ds
