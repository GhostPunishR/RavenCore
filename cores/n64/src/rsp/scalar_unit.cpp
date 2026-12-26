#include "rsp/scalar_unit.hpp"

#include "support/big_endian.hpp"

#include <type_traits>

namespace ravenemu::n64 {
namespace {

constexpr unsigned rs_of(std::uint32_t code) noexcept { return (code >> 21U) & 31U; }
constexpr unsigned rt_of(std::uint32_t code) noexcept { return (code >> 16U) & 31U; }
constexpr unsigned rd_of(std::uint32_t code) noexcept { return (code >> 11U) & 31U; }

constexpr std::uint32_t signed_immediate(std::uint32_t code) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(code)));
}
constexpr bool less(std::uint32_t a, std::uint32_t b) noexcept { return static_cast<std::int32_t>(a) < static_cast<std::int32_t>(b); }
constexpr bool negative(std::uint32_t value) noexcept { return (value >> 31U) != 0; }

} // namespace

void ScalarUnit::run(std::uint32_t count) noexcept {
    for (; count != 0 && signal_.running(); --count) {
        execute(signal_.fetch());
        registers_[0] = 0;
        signal_.finish_instruction();
    }
}

// Une adresse non alignée est permise : les octets se suivent, et la DMEM
// recommence après son dernier.
template <class T>
T ScalarUnit::load(std::uint32_t address) const noexcept {
    const auto data = signal_.data();
    address &= SignalProcessor::bank_size - 1U;
    if (address + sizeof(T) <= SignalProcessor::bank_size) return load_big_endian<T>(data.data() + address);
    std::uint32_t value = 0;
    for (std::uint32_t i = 0; i < sizeof(T); ++i) value = (value << 8U) | data[(address + i) & (SignalProcessor::bank_size - 1U)];
    return static_cast<T>(value);
}

template <class T>
void ScalarUnit::store(std::uint32_t address, std::uint32_t value) noexcept {
    const auto data = signal_.data();
    address &= SignalProcessor::bank_size - 1U;
    if (address + sizeof(T) <= SignalProcessor::bank_size) {
        store_big_endian(data.data() + address, static_cast<T>(value));
        return;
    }
    for (std::uint32_t i = 0; i < sizeof(T); ++i) {
        data[(address + i) & (SignalProcessor::bank_size - 1U)] = static_cast<std::uint8_t>(value >> (8U * (sizeof(T) - 1U - i)));
    }
}

void ScalarUnit::jump(std::uint32_t address) noexcept { signal_.jump(address); }

void ScalarUnit::branch(bool taken, std::uint32_t code) noexcept {
    // Au moment d'exécuter, le compteur désigne déjà l'instruction suivante.
    if (taken) jump(signal_.program_counter() + (signed_immediate(code) << 2U));
}

std::uint32_t ScalarUnit::link() const noexcept { return (signal_.program_counter() + 4U) & 0xFFCU; }

void ScalarUnit::execute(std::uint32_t code) noexcept {
    const std::uint32_t rs = registers_[rs_of(code)];
    auto& rt = registers_[rt_of(code)];
    const std::uint32_t address = rs + signed_immediate(code);
    const auto extended = [](auto value) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::make_signed_t<decltype(value)>>(value))); };
    switch (code >> 26U) {
    case 0x00: execute_special(code); break;
    case 0x01: { // BLTZ, BGEZ et leurs formes avec retour, notées dans rt
        const bool taken = negative(rs) != ((code & 0x10000U) != 0);
        if ((code & 0x100000U) != 0) registers_[31] = link();
        branch(taken, code);
        break;
    }
    case 0x03: registers_[31] = link(); [[fallthrough]]; // JAL
    case 0x02: jump(code << 2U); break;                  // J
    case 0x04: branch(rs == rt, code); break;
    case 0x05: branch(rs != rt, code); break;
    case 0x06: branch(negative(rs) || rs == 0, code); break;
    case 0x07: branch(!negative(rs) && rs != 0, code); break;
    case 0x08: // ADDI n'a pas d'exception de débordement ici
    case 0x09: rt = address; break;
    case 0x0A: rt = less(rs, signed_immediate(code)) ? 1U : 0U; break;
    case 0x0B: rt = rs < signed_immediate(code) ? 1U : 0U; break;
    case 0x0C: rt = rs & (code & 0xFFFFU); break;
    case 0x0D: rt = rs | (code & 0xFFFFU); break;
    case 0x0E: rt = rs ^ (code & 0xFFFFU); break;
    case 0x0F: rt = code << 16U; break;
    case 0x10: execute_system(code); break;
    case 0x12:
        if ((code & 0x02000000U) != 0) vectors_.execute(code);
        else execute_vector_move(code);
        break;
    case 0x20: rt = extended(load<std::uint8_t>(address)); break;
    case 0x21: rt = extended(load<std::uint16_t>(address)); break;
    case 0x23:
    case 0x27: rt = load<std::uint32_t>(address); break;
    case 0x24: rt = load<std::uint8_t>(address); break;
    case 0x25: rt = load<std::uint16_t>(address); break;
    case 0x28: store<std::uint8_t>(address, rt); break;
    case 0x29: store<std::uint16_t>(address, rt); break;
    case 0x2B: store<std::uint32_t>(address, rt); break;
    case 0x32: vectors_.load(code, rs, signal_.data()); break;
    case 0x3A: vectors_.store(code, rs, signal_.data()); break;
    default: break; // un code inconnu ne fait rien : le RSP n'a pas d'exception
    }
}

void ScalarUnit::execute_special(std::uint32_t code) noexcept {
    const std::uint32_t rs = registers_[rs_of(code)];
    const std::uint32_t rt = registers_[rt_of(code)];
    auto& rd = registers_[rd_of(code)];
    const unsigned shift = (code >> 6U) & 31U;
    const auto arithmetic_shift = [](std::uint32_t value, unsigned count) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> count); };
    switch (code & 0x3FU) {
    case 0x00: rd = rt << shift; break;
    case 0x02: rd = rt >> shift; break;
    case 0x03: rd = arithmetic_shift(rt, shift); break;
    case 0x04: rd = rt << (rs & 31U); break;
    case 0x06: rd = rt >> (rs & 31U); break;
    case 0x07: rd = arithmetic_shift(rt, rs & 31U); break;
    case 0x09: rd = link(); [[fallthrough]]; // JALR
    case 0x08: jump(rs); break;              // JR
    case 0x0D: signal_.reach_break(); break;
    case 0x20:
    case 0x21: rd = rs + rt; break;
    case 0x22:
    case 0x23: rd = rs - rt; break;
    case 0x24: rd = rs & rt; break;
    case 0x25: rd = rs | rt; break;
    case 0x26: rd = rs ^ rt; break;
    case 0x27: rd = ~(rs | rt); break;
    case 0x2A: rd = less(rs, rt) ? 1U : 0U; break;
    case 0x2B: rd = rs < rt ? 1U : 0U; break;
    default: break;
    }
}

// COP0 : les registres du SP (0 à 7) et du RDP (8 à 15), les mêmes que voit le
// processeur principal.
void ScalarUnit::execute_system(std::uint32_t code) noexcept {
    const std::uint32_t index = rd_of(code) & 15U;
    const std::uint32_t address = (index & 7U) * 4U;
    auto& rt = registers_[rt_of(code)];
    switch (rs_of(code)) {
    case 0x00: rt = index < 8 ? signal_.read_from_program(address) : display_.read(address); break;
    case 0x04: index < 8 ? signal_.write(address, rt) : display_.write(address, rt); break;
    default: break;
    }
}

void ScalarUnit::execute_vector_move(std::uint32_t code) noexcept {
    const unsigned index = rd_of(code);
    const unsigned element = (code >> 7U) & 15U;
    auto& rt = registers_[rt_of(code)];
    switch (rs_of(code)) {
    case 0x00: rt = vectors_.read_element(index, element); break;
    case 0x02: rt = vectors_.read_flags(index); break;
    case 0x04: vectors_.write_element(index, element, rt); break;
    case 0x06: vectors_.write_flags(index, rt); break;
    default: break;
    }
}

} // namespace ravenemu::n64
