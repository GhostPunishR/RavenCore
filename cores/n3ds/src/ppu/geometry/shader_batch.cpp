#include "ppu/geometry/shader_batch.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace ravenemu::n3ds {

namespace {

using Lanes = ShaderBatch::Lanes;
using LaneMask = ShaderBatch::LaneMask;

constexpr float infinity = std::numeric_limits<float>::infinity();
// Un programme plus long repasse sommet par sommet, ce qui compte son travail au plus juste.
constexpr std::uint32_t instruction_limit = 1U << 14U;

template <class Function>
void each(Lanes& output, Function&& function) noexcept {
    alignas(16) Lanes result;
    for (std::size_t lane = 0; lane < result.size(); ++lane) result[lane] = function(lane);
    output = result;
}
[[nodiscard]] bool has_nan(const Lanes& values) noexcept {
    std::int32_t found = 0;
    for (const auto value : values) found |= value != value ? 1 : 0;
    return found != 0;
}
// Zéro l'emporte sur l'infini, mais pas sur un NaN.
[[nodiscard]] float product(float a, float b) noexcept {
    const auto result = a * b;
    return result != result && a == a && b == b ? 0.0F : result;
}
// La règle ci-dessus ne change qu'un NaN : le calcul ordinaire suffit s'il n'en sort aucun.
template <class Quick, class Exact>
void each_product(Lanes& output, Quick&& quick, Exact&& exact) noexcept {
    each(output, quick);
    if (has_nan(output)) [[unlikely]]
        each(output, exact);
}

template <class Test>
[[nodiscard]] LaneMask test(const Lanes& a, const Lanes& b, Test&& function) noexcept {
    LaneMask mask = 0;
    for (std::size_t lane = 0; lane < a.size(); ++lane) mask |= static_cast<LaneMask>(function(a[lane], b[lane])) << lane;
    return mask;
}
[[nodiscard]] LaneMask compared(std::uint8_t comparison, const Lanes& a, const Lanes& b) noexcept {
    switch (comparison) {
    case 0: return test(a, b, [](float x, float y) { return x == y; });
    case 1: return test(a, b, [](float x, float y) { return x != y; });
    case 2: return test(a, b, [](float x, float y) { return x < y; });
    case 3: return test(a, b, [](float x, float y) { return x <= y; });
    case 4: return test(a, b, [](float x, float y) { return x > y; });
    case 5: return test(a, b, [](float x, float y) { return x >= y; });
    default: return ~LaneMask{0};
    }
}

} // namespace

bool ShaderBatch::run(std::uint32_t entry, std::size_t count) {
    std::fill(registers_.begin() + ShaderUnit::first_temporary, registers_.end(), Register{});
    outputs_ = {};
    offsets_ = {};
    flags_ = {};
    all_ = (LaneMask{1} << count) - 1U;
    waiting_count_ = 0;
    group_ = {.lanes = all_, .address = entry, .flow = {}};
    for (;;) {
        if (!run_group()) return false;
        for (std::size_t lane = 0; lane < count; ++lane)
            if ((group_.lanes >> lane & 1U) != 0) instructions_[lane] = group_.done;
        if (waiting_count_ == 0) return true;
        group_ = waiting_[--waiting_count_];
    }
}

bool ShaderBatch::run_group() noexcept {
    for (; group_.done < instruction_limit; ++group_.done) {
        if (group_.address >= ShaderUnit::code_size) return true;
        const auto& instruction = unit_.fetch(group_.address);
        const auto next = group_.address + 1U;
        switch (instruction.operation) {
        case Operation::end: ++group_.done; return true;
        case Operation::move_address: move_address(instruction); break;
        case Operation::compare: compare(instruction); break;
        // Sans programme de primitives, personne ne reçoit les sommets émis.
        case Operation::emit:
        case Operation::set_emit: break;
        default:
            if (instruction.operation < Operation::move_address || instruction.operation == Operation::move ||
                instruction.operation == Operation::multiply_add) {
                calculate(instruction);
                break;
            }
            branch(instruction, next);
            continue;
        }
        group_.address = group_.flow.close_blocks(next, next, group_.counter);
    }
    return false;
}

// --- Déroulement ---

ShaderBatch::LaneMask ShaderBatch::condition(const ShaderInstruction& instruction) const noexcept {
    const auto x = instruction.expected[0] ? flags_[0] : ~flags_[0];
    const auto y = instruction.expected[1] ? flags_[1] : ~flags_[1];
    switch (instruction.condition) {
    case 0: return x | y;
    case 1: return x & y;
    case 2: return x;
    default: return y;
    }
}

void ShaderBatch::branch(const ShaderInstruction& instruction, std::uint32_t next) noexcept {
    const auto follow = [&](Group& group, bool taken) {
        group.address = group.flow.branch(instruction, next, taken, unit_.integers, group.counter);
    };
    switch (instruction.operation) {
    case Operation::call_condition:
    case Operation::if_condition:
    case Operation::break_condition:
    case Operation::jump_condition: break;
    default: return follow(group_, unit_.taken(instruction));
    }
    const auto taken = condition(instruction) & group_.lanes;
    if (taken == 0 || taken == group_.lanes) return follow(group_, taken != 0);
    auto& other = waiting_[waiting_count_++] = group_;
    other.lanes &= ~taken;
    ++other.done;
    follow(other, false);
    group_.lanes = taken;
    follow(group_, true);
}

// --- Opérandes ---

const ShaderBatch::Lanes& ShaderBatch::operand(const ShaderInstruction::Source& source, unsigned component, Lanes& room) const noexcept {
    const std::size_t place = source.swizzle[component];
    const auto* values = &room;
    if (source.index >= ShaderUnit::first_constant) read_constant(source, place, room);
    else values = &registers_[source.index][place];
    if (!source.negated) return *values;
    each(room, [&](std::size_t lane) { return -(*values)[lane]; });
    return room;
}

void ShaderBatch::read_constant(const ShaderInstruction::Source& source, std::size_t place, Lanes& room) const noexcept {
    const auto constant = [&](std::int32_t offset) {
        const auto index = source.index - ShaderUnit::first_constant + static_cast<std::uint32_t>(offset);
        // Au-delà des constantes se lit un zéro, que le signe de l'opérande ne change pas.
        return index < ShaderUnit::constant_count ? unit_.registers_[ShaderUnit::first_constant + index][place] : source.negated ? -0.0F : 0.0F;
    };
    if (source.relative == 0) return room.fill(constant(0));
    if (source.relative == 3) return room.fill(constant(group_.counter));
    const auto& offsets = offsets_[source.relative - 1U];
    for (std::size_t lane = 0; lane < lanes; ++lane) room[lane] = constant(offsets[lane]);
}

void ShaderBatch::store(Lanes& target, const Lanes& values) const noexcept {
    if (group_.lanes == all_) target = values;
    else
        for (std::size_t lane = 0; lane < lanes; ++lane)
            if ((group_.lanes >> lane & 1U) != 0) target[lane] = values[lane];
}

void ShaderBatch::write(const ShaderInstruction& instruction, const Register& results, bool single) noexcept {
    auto& target = instruction.destination < ShaderUnit::first_temporary ? outputs_[instruction.destination] : registers_[instruction.destination];
    for (unsigned component = 0; component < 4; ++component)
        if ((instruction.mask >> component & 1U) != 0) store(target[component], results[single ? 0U : component]);
}

// --- Calculs ---

class ShaderBatch::Operands {
public:
    Operands(const ShaderBatch& batch, const ShaderInstruction& instruction) noexcept : batch_(batch), instruction_(instruction) {}
    [[nodiscard]] const Lanes& operator()(unsigned number, unsigned component) noexcept {
        return batch_.operand(instruction_.sources[number], component, rooms_[number][component]);
    }

private:
    const ShaderBatch& batch_;
    const ShaderInstruction& instruction_;
    alignas(16) std::array<Register, 3> rooms_;
};

void ShaderBatch::scalar_product(Operation operation, Operands& read, Lanes& result) noexcept {
    const auto &x = read(0, 0), &y = read(0, 1), &z = read(0, 2);
    const auto &a = read(1, 0), &b = read(1, 1), &c = read(1, 2);
    if (operation == Operation::dot3)
        return each_product(result, [&](std::size_t i) { return x[i] * a[i] + y[i] * b[i] + z[i] * c[i]; },
                            [&](std::size_t i) { return product(x[i], a[i]) + product(y[i], b[i]) + product(z[i], c[i]); });
    const auto& d = read(1, 3);
    if (operation == Operation::dot_homogeneous)
        return each_product(result, [&](std::size_t i) { return x[i] * a[i] + y[i] * b[i] + z[i] * c[i] + d[i]; },
                            [&](std::size_t i) { return product(x[i], a[i]) + product(y[i], b[i]) + product(z[i], c[i]) + d[i]; });
    const auto& w = read(0, 3);
    each_product(result, [&](std::size_t i) { return x[i] * a[i] + y[i] * b[i] + z[i] * c[i] + w[i] * d[i]; },
                 [&](std::size_t i) { return product(x[i], a[i]) + product(y[i], b[i]) + product(z[i], c[i]) + product(w[i], d[i]); });
}

void ShaderBatch::calculate(const ShaderInstruction& instruction) noexcept {
    alignas(16) std::array<Lanes, 4> results;
    Operands read{*this, instruction};
    // Un résultat par composante écrite, ou un seul pour toutes.
    const auto componentwise = [&](auto&& function) {
        for (unsigned component = 0; component < 4; ++component)
            if ((instruction.mask >> component & 1U) != 0) function(component, results[component]);
    };
    bool single = false;
    const auto scalar = [&](auto&& function) {
        const auto& a = read(0, 0);
        each(results[0], [&](std::size_t i) { return function(a[i]); });
        single = true;
    };
    const auto pairwise = [&](auto&& function) {
        componentwise([&](unsigned component, Lanes& result) {
            const auto &a = read(0, component), &b = read(1, component);
            each(result, [&](std::size_t i) { return function(a[i], b[i]); });
        });
    };
    switch (instruction.operation) {
    case Operation::add: pairwise([](float a, float b) { return a + b; }); break;
    case Operation::multiply:
        componentwise([&](unsigned component, Lanes& result) {
            const auto &a = read(0, component), &b = read(1, component);
            each_product(result, [&](std::size_t i) { return a[i] * b[i]; }, [&](std::size_t i) { return product(a[i], b[i]); });
        });
        break;
    case Operation::multiply_add:
        componentwise([&](unsigned component, Lanes& result) {
            const auto &a = read(0, component), &b = read(1, component), &c = read(2, component);
            each_product(result, [&](std::size_t i) { return a[i] * b[i] + c[i]; }, [&](std::size_t i) { return product(a[i], b[i]) + c[i]; });
        });
        break;
    case Operation::dot3:
    case Operation::dot4:
    case Operation::dot_homogeneous:
        scalar_product(instruction.operation, read, results[0]);
        single = true;
        break;
    case Operation::distance:
        componentwise([&](unsigned component, Lanes& result) {
            if (component == 0) return result.fill(1.0F);
            if (component == 2) result = read(0, 2);
            else if (component == 3) result = read(1, 3);
            else {
                const auto &a = read(0, 1), &b = read(1, 1);
                each(result, [&](std::size_t i) { return product(a[i], b[i]); });
            }
        });
        break;
    case Operation::move: componentwise([&](unsigned component, Lanes& result) { result = read(0, component); }); break;
    // Ces deux-là rendent leur second opérande dès qu'une comparaison échoue.
    case Operation::maximum: pairwise([](float a, float b) { return a > b ? a : b; }); break;
    case Operation::minimum: pairwise([](float a, float b) { return a < b ? a : b; }); break;
    case Operation::greater_equal: pairwise([](float a, float b) { return a >= b ? 1.0F : 0.0F; }); break;
    case Operation::less: pairwise([](float a, float b) { return a < b ? 1.0F : 0.0F; }); break;
    case Operation::floor:
        componentwise([&](unsigned component, Lanes& result) {
            const auto& a = read(0, component);
            each(result, [&](std::size_t i) { return std::floor(a[i]); });
        });
        break;
    case Operation::exp2: scalar([](float a) { return std::exp2(a); }); break;
    case Operation::log2: scalar([](float a) { return std::log2(a); }); break;
    case Operation::reciprocal: scalar([](float a) { return a == 0.0F ? infinity : 1.0F / a; }); break;
    case Operation::reciprocal_root: scalar([](float a) { return a == 0.0F ? infinity : 1.0F / std::sqrt(a); }); break;
    case Operation::light:
        componentwise([&](unsigned component, Lanes& result) {
            constexpr float limit = 127.99609375F;  // 0x7fff / 0x100
            if (component == 2) return result.fill(0.0F);
            const auto& a = read(0, component);
            if (component == 1) each(result, [&](std::size_t i) { return std::clamp(a[i], -limit, limit); });
            else each(result, [&](std::size_t i) { return a[i] > 0.0F ? a[i] : 0.0F; });
        });
        break;
    default: return;
    }
    write(instruction, results, single);
}

void ShaderBatch::move_address(const ShaderInstruction& instruction) noexcept {
    alignas(16) std::array<Lanes, 2> rooms;
    // Lus tous deux avant d'écrire : l'opérande peut dépendre d'un décalage.
    const std::array values{&operand(instruction.sources[0], 0, rooms[0]), &operand(instruction.sources[0], 1, rooms[1])};
    for (unsigned component = 0; component < 2; ++component) {
        if ((instruction.mask >> component & 1U) == 0) continue;
        for (std::size_t lane = 0; lane < lanes; ++lane)
            if ((group_.lanes >> lane & 1U) != 0) offsets_[component][lane] = ShaderUnit::offset_of((*values[component])[lane]);
    }
}

void ShaderBatch::compare(const ShaderInstruction& instruction) noexcept {
    alignas(16) std::array<Lanes, 2> rooms;
    for (unsigned component = 0; component < 2; ++component) {
        const auto& a = operand(instruction.sources[0], component, rooms[0]);
        const auto& b = operand(instruction.sources[1], component, rooms[1]);
        flags_[component] = (flags_[component] & ~group_.lanes) | (compared(instruction.comparisons[component], a, b) & group_.lanes);
    }
}

} // namespace ravenemu::n3ds
