#include "cpu/processor.hpp"

namespace ravenemu::n3ds {

// Le code recompilé et l'interpréteur se partagent les mêmes registres : chacun
// reprend où l'autre s'est arrêté.
void Processor::run_recompiled() {
    const auto target = [this] { return cpu_.pc() | (cpu_.regs.thumb ? 1U : 0U); };
    // La tranche précédente a pu finir au milieu d'un bloc. Plutôt que d'en compiler
    // un autre à cet endroit de hasard, l'interpréteur va jusqu'au prochain saut.
    while (executed_ < limit_ && !recompiler_->knows(target())) {
        const auto before = cpu_.pc();
        interpret_one();
        if (cpu_.pc() - before > 4U) break;
    }
    while (executed_ < limit_) {
        if (floats_.uses_vectors()) {
            interpret_one();
            continue;
        }
        const auto budget = limit_ - executed_;
        const auto stop = recompiler_->run(cpu_.regs.r.data(), target(), budget);
        executed_ += budget - stop.remaining;
        cpu_.jump(stop.target, (stop.target & 1U) != 0);
        if (executed_ >= limit_) return;
        if (stop.reason == recompiler::Recompiler::Reason::interpret_rest) interpret();
        else interpret_one();
    }
}

recompiler::Layout Processor::layout() const noexcept {
    const auto& regs = cpu_.regs;
    const auto place = [&regs](const void* member) {
        return static_cast<std::uint32_t>(static_cast<const std::uint8_t*>(member) -
                                          reinterpret_cast<const std::uint8_t*>(regs.r.data()));
    };
    return {.negative = place(&regs.n),
            .zero = place(&regs.z),
            .carry = place(&regs.c),
            .overflow = place(&regs.v),
            .sticky_overflow = place(&regs.q),
            .floats = place(floats_.words_place()),
            .float_control = place(floats_.control_place()),
            .local_storage = place(&local_storage_),
            .reservation = place(cpu_.reservation()),
            .reserved_address = place(cpu_.reserved_address())};
}

} // namespace ravenemu::n3ds
