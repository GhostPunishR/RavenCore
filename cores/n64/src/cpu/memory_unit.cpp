#include "cpu/memory_access.hpp"

// Accès mal alignés du VR4300, et opérations de cache.
namespace ravenemu::n64 {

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

// Sans caches émulés, une opération de cache n'a rien à faire ; son adresse est
// pourtant traduite, et peut lever une exception.
void Cpu::cache_operation(std::uint32_t op) noexcept {
    std::uint32_t physical = 0;
    static_cast<void>(translate(registers_[rs(op)] + immediate(op), Access::load, physical));
}

} // namespace ravenemu::n64
