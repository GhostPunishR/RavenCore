#include "cpu/memory_access.hpp"

#include <type_traits>

// Lectures et écritures mémoire du VR4300.
namespace ravenemu::n64 {

template <class T, bool Signed>
void Cpu::load_register(std::uint32_t op) noexcept {
    T value{};
    if (!load(registers_[rs(op)] + immediate(op), value)) return;
    if constexpr (Signed) set_reg(rt(op), static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::make_signed_t<T>>(value))));
    else set_reg(rt(op), value);
}

// LWL et LWR lisent un mot mal aligné en deux fois. Chacune lit le mot aligné
// et n'en garde que les octets de son côté.
void Cpu::load_word_part(std::uint32_t op, bool left) noexcept {
    const auto address = registers_[rs(op)] + immediate(op);
    const auto position = static_cast<unsigned>(address & 3U) * 8U;
    std::uint32_t word = 0;
    std::uint32_t physical = 0;
    if (!translate(address, Access::load, physical)) return;
    word = bus_.read<std::uint32_t>(physical & ~3U);
    const auto previous = registers_[rt(op)];
    const auto low = static_cast<std::uint32_t>(previous);
    if (left) {
        const std::uint32_t kept = position == 0 ? 0U : low & (0xFFFFFFFFU >> (32U - position));
        set_reg(rt(op), extend((word << position) | kept));
    } else if (position == 24) {
        set_reg(rt(op), extend(word));
    } else {
        // Un mot incomplet ne touche pas la moitié haute du registre.
        const std::uint32_t shifted = word >> (24U - position);
        const std::uint32_t mask = 0xFFFFFFFFU >> (24U - position);
        set_reg(rt(op), (previous & 0xFFFFFFFF00000000ULL) | (low & ~mask) | shifted);
    }
}

void Cpu::load_double_part(std::uint32_t op, bool left) noexcept {
    const auto address = registers_[rs(op)] + immediate(op);
    const auto position = static_cast<unsigned>(address & 7U) * 8U;
    std::uint32_t physical = 0;
    if (!translate(address, Access::load, physical)) return;
    const auto word = bus_.read<std::uint64_t>(physical & ~7U);
    const auto previous = registers_[rt(op)];
    if (left) {
        const std::uint64_t kept = position == 0 ? 0U : previous & (~std::uint64_t{0} >> (64U - position));
        set_reg(rt(op), (word << position) | kept);
    } else {
        const std::uint64_t mask = ~std::uint64_t{0} >> (56U - position);
        set_reg(rt(op), (previous & ~mask) | (word >> (56U - position)));
    }
}

void Cpu::store_word_part(std::uint32_t op, bool left) noexcept {
    const auto address = registers_[rs(op)] + immediate(op);
    const auto position = static_cast<unsigned>(address & 3U) * 8U;
    const auto value = static_cast<std::uint32_t>(registers_[rt(op)]);
    std::uint32_t physical = 0;
    if (!translate(address, Access::store, physical)) return;
    physical &= ~3U;
    const auto word = bus_.read<std::uint32_t>(physical);
    const std::uint32_t mask = left ? 0xFFFFFFFFU >> position : 0xFFFFFFFFU << (24U - position);
    const std::uint32_t shifted = left ? value >> position : value << (24U - position);
    bus_.write<std::uint32_t>(physical, (word & ~mask) | shifted);
}

void Cpu::store_double_part(std::uint32_t op, bool left) noexcept {
    const auto address = registers_[rs(op)] + immediate(op);
    const auto position = static_cast<unsigned>(address & 7U) * 8U;
    const auto value = registers_[rt(op)];
    std::uint32_t physical = 0;
    if (!translate(address, Access::store, physical)) return;
    physical &= ~7U;
    const auto word = bus_.read<std::uint64_t>(physical);
    const std::uint64_t mask = left ? ~std::uint64_t{0} >> position : ~std::uint64_t{0} << (56U - position);
    const std::uint64_t shifted = left ? value >> position : value << (56U - position);
    bus_.write<std::uint64_t>(physical, (word & ~mask) | shifted);
}

// LL marque le début d'une modification, SC ne l'écrit que si rien (un retour
// d'exception) ne l'a interrompue. L'adresse n'est pas comparée.
template <class T>
void Cpu::load_linked(std::uint32_t op) noexcept {
    const auto address = registers_[rs(op)] + immediate(op);
    T value{};
    std::uint32_t physical = 0;
    if (!load(address, value) || !translate(address, Access::load, physical)) return;
    system_.set_load_linked(physical);
    linked_ = true;
    set_reg(rt(op), static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::make_signed_t<T>>(value))));
}

template <class T>
void Cpu::store_conditional(std::uint32_t op) noexcept {
    if (linked_ && !store<T>(registers_[rs(op)] + immediate(op), registers_[rt(op)])) return;
    set_reg(rt(op), linked_ ? 1U : 0U);
}

template <class T>
void Cpu::load_float(std::uint32_t op) noexcept {
    if (!require_coprocessor(1)) return;
    T value{};
    if (!load(registers_[rs(op)] + immediate(op), value)) return;
    if constexpr (sizeof(T) == 4) floats_.write_word(rt(op), value);
    else floats_.write_double(rt(op), value);
}

template <class T>
void Cpu::store_float(std::uint32_t op) noexcept {
    if (!require_coprocessor(1)) return;
    const std::uint64_t value = sizeof(T) == 4 ? floats_.read_word(rt(op)) : floats_.read_double(rt(op));
    static_cast<void>(store<T>(registers_[rs(op)] + immediate(op), value));
}

// Sans caches émulés, une opération de cache n'a rien à faire ; son adresse est
// pourtant traduite, et peut lever une exception.
void Cpu::cache_operation(std::uint32_t op) noexcept {
    std::uint32_t physical = 0;
    static_cast<void>(translate(registers_[rs(op)] + immediate(op), Access::load, physical));
}

void Cpu::execute_memory(std::uint32_t op) noexcept {
    const auto address = [&] { return registers_[rs(op)] + immediate(op); };
    const auto value = registers_[rt(op)];
    const auto code = op >> 26U;
    const bool wide = code == 0x1A || code == 0x1B || code == 0x27 || code == 0x2C || code == 0x2D || code == 0x34 || code == 0x37
        || code == 0x3C || code == 0x3F;
    if (wide && !system_.wide_instructions()) return raise(Exception::reserved_instruction);
    switch (code) {
    case 0x1A: load_double_part(op, true); break;
    case 0x1B: load_double_part(op, false); break;
    case 0x20: load_register<std::uint8_t, true>(op); break;
    case 0x21: load_register<std::uint16_t, true>(op); break;
    case 0x22: load_word_part(op, true); break;
    case 0x23: load_register<std::uint32_t, true>(op); break;
    case 0x24: load_register<std::uint8_t, false>(op); break;
    case 0x25: load_register<std::uint16_t, false>(op); break;
    case 0x26: load_word_part(op, false); break;
    case 0x27: load_register<std::uint32_t, false>(op); break;
    case 0x28: static_cast<void>(store<std::uint8_t>(address(), value)); break;
    case 0x29: static_cast<void>(store<std::uint16_t>(address(), value)); break;
    case 0x2A: store_word_part(op, true); break;
    case 0x2B: static_cast<void>(store<std::uint32_t>(address(), value)); break;
    case 0x2C: store_double_part(op, true); break;
    case 0x2D: store_double_part(op, false); break;
    case 0x2E: store_word_part(op, false); break;
    case 0x2F: cache_operation(op); break;
    case 0x30: load_linked<std::uint32_t>(op); break;
    case 0x31: load_float<std::uint32_t>(op); break;
    case 0x34: load_linked<std::uint64_t>(op); break;
    case 0x35: load_float<std::uint64_t>(op); break;
    case 0x37: load_register<std::uint64_t, false>(op); break;
    case 0x38: store_conditional<std::uint32_t>(op); break;
    case 0x39: store_float<std::uint32_t>(op); break;
    case 0x3C: store_conditional<std::uint64_t>(op); break;
    case 0x3D: store_float<std::uint64_t>(op); break;
    case 0x3F: static_cast<void>(store<std::uint64_t>(address(), value)); break;
    case 0x32:
    case 0x36:
    case 0x3A:
    case 0x3E: static_cast<void>(require_coprocessor(2)); break; // rien au bout du coprocesseur 2
    default: raise(Exception::reserved_instruction); break;
    }
}

} // namespace ravenemu::n64
