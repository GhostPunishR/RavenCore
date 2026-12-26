#include "cpu/cpu.hpp"

#include <limits>

// Additions surveillées, multiplications et divisions du VR4300.
namespace ravenemu::n64 {
namespace {

struct Product {
    std::uint64_t high;
    std::uint64_t low;
};

Product multiply_unsigned(std::uint64_t a, std::uint64_t b) noexcept {
    const std::uint64_t a_low = static_cast<std::uint32_t>(a);
    const std::uint64_t a_high = a >> 32U;
    const std::uint64_t b_low = static_cast<std::uint32_t>(b);
    const std::uint64_t b_high = b >> 32U;
    const std::uint64_t low = a_low * b_low;
    const std::uint64_t cross = a_high * b_low + (low >> 32U);
    const std::uint64_t middle = a_low * b_high + static_cast<std::uint32_t>(cross);
    return {a_high * b_high + (cross >> 32U) + (middle >> 32U), (middle << 32U) | static_cast<std::uint32_t>(low)};
}

} // namespace

void Cpu::add_checked(unsigned target, std::uint64_t a, std::uint64_t b) noexcept {
    const auto x = static_cast<std::uint32_t>(a);
    const auto y = static_cast<std::uint32_t>(b);
    const auto sum = x + y;
    if ((~(x ^ y) & (x ^ sum) & 0x80000000U) != 0) return raise(Exception::overflow);
    set_reg(target, extend(sum));
}

void Cpu::subtract_checked(unsigned target, std::uint64_t a, std::uint64_t b) noexcept {
    const auto x = static_cast<std::uint32_t>(a);
    const auto y = static_cast<std::uint32_t>(b);
    const auto difference = x - y;
    if (((x ^ y) & (x ^ difference) & 0x80000000U) != 0) return raise(Exception::overflow);
    set_reg(target, extend(difference));
}

void Cpu::add_checked_wide(unsigned target, std::uint64_t a, std::uint64_t b) noexcept {
    const auto sum = a + b;
    if (((~(a ^ b) & (a ^ sum)) >> 63U) != 0) return raise(Exception::overflow);
    set_reg(target, sum);
}

void Cpu::subtract_checked_wide(unsigned target, std::uint64_t a, std::uint64_t b) noexcept {
    const auto difference = a - b;
    if ((((a ^ b) & (a ^ difference)) >> 63U) != 0) return raise(Exception::overflow);
    set_reg(target, difference);
}

// MULT prend 35 bits de son second opérande, et 64 du premier : un registre mal
// étendu se voit donc dans le résultat.
void Cpu::multiply(std::uint32_t op) noexcept {
    std::uint64_t product = 0;
    if ((op & 1U) == 0) {
        const auto second = static_cast<std::uint64_t>(static_cast<std::int64_t>(registers_[rt(op)] << 29U) >> 29U);
        product = registers_[rs(op)] * second;
    } else {
        product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(registers_[rs(op)])) * static_cast<std::uint32_t>(registers_[rt(op)]);
    }
    low_ = extend(static_cast<std::uint32_t>(product));
    high_ = extend(static_cast<std::uint32_t>(product >> 32U));
}

void Cpu::multiply_wide(std::uint32_t op) noexcept {
    const auto a = registers_[rs(op)];
    const auto b = registers_[rt(op)];
    const auto product = multiply_unsigned(a, b);
    low_ = product.low;
    high_ = product.high;
    if ((op & 1U) != 0) return;
    // Produit signé : chaque opérande négatif compte 2^64 de trop.
    if ((a >> 63U) != 0) high_ -= b;
    if ((b >> 63U) != 0) high_ -= a;
}

// Diviser par zéro ne lève rien : le quotient vaut -1 (ou 1 pour un dividende
// négatif) et le reste, le dividende.
void Cpu::divide(std::uint32_t op) noexcept {
    const auto dividend = static_cast<std::uint32_t>(registers_[rs(op)]);
    const auto divisor = static_cast<std::uint32_t>(registers_[rt(op)]);
    if ((op & 1U) != 0) {
        low_ = divisor == 0 ? ~std::uint64_t{0} : extend(dividend / divisor);
        high_ = extend(divisor == 0 ? dividend : dividend % divisor);
        return;
    }
    // En 64 bits, 0x80000000 / -1 ne déborde pas.
    const auto a = static_cast<std::int64_t>(static_cast<std::int32_t>(dividend));
    const auto b = static_cast<std::int64_t>(static_cast<std::int32_t>(divisor));
    if (b == 0) {
        low_ = a < 0 ? 1U : ~std::uint64_t{0};
        high_ = extend(dividend);
    } else {
        low_ = extend(static_cast<std::uint32_t>(a / b));
        high_ = extend(static_cast<std::uint32_t>(a % b));
    }
}

void Cpu::divide_wide(std::uint32_t op) noexcept {
    const auto dividend = registers_[rs(op)];
    const auto divisor = registers_[rt(op)];
    if ((op & 1U) != 0) {
        low_ = divisor == 0 ? ~std::uint64_t{0} : dividend / divisor;
        high_ = divisor == 0 ? dividend : dividend % divisor;
        return;
    }
    const auto a = static_cast<std::int64_t>(dividend);
    const auto b = static_cast<std::int64_t>(divisor);
    if (b == 0) {
        low_ = a < 0 ? 1U : ~std::uint64_t{0};
        high_ = dividend;
    } else if (a == std::numeric_limits<std::int64_t>::min() && b == -1) {
        low_ = dividend;
        high_ = 0;
    } else {
        low_ = static_cast<std::uint64_t>(a / b);
        high_ = static_cast<std::uint64_t>(a % b);
    }
}

} // namespace ravenemu::n64
