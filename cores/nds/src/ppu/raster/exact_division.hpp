#pragma once

#include <cmath>
#include <cstdint>

// Divisions entières tronquées par multiplication par l'inverse : plusieurs
// par point, et par un même diviseur ; une seule division flottante suffit
// alors, et le compilateur les fait par paquets. Le résultat est exactement
// celui de la division entière :
// - `truncated_quotient` : le demi ajouté au numérateur entier éloigne le
//   quotient de tout entier d'au moins 1/2d, quand l'erreur des deux arrondis
//   reste sous |n / d| × 2^-52, donc sous 1/2d tant que |n| < 2^51 ;
// - `large_quotient` : n = m × 2^16, trop grand pour cela (m < 2^40, quotient
//   sous 2^20, d < 2^36) ; le quotient, juste à une unité près, se corrige par
//   le reste, calculé sans arrondi en coupant d en deux moitiés de 18 bits.
namespace ravenemu::nds {

[[nodiscard]] inline std::int32_t truncated_quotient(double n, double inverse) noexcept {
    return static_cast<std::int32_t>((n + std::copysign(0.5, n)) * inverse);
}

[[nodiscard]] inline std::int32_t large_quotient(double m, double d, double inverse) noexcept {
    constexpr double half = 262'144.0;  // 2^18
    const auto n = m * 65'536.0;
    const auto quotient = static_cast<std::int32_t>(n * inverse);
    const auto high = static_cast<double>(static_cast<std::int32_t>(d * (1.0 / half)));
    const auto low = d - high * half;
    const auto remainder = (n - quotient * high * half) - quotient * low;
    return quotient - (remainder < 0.0 ? 1 : 0) + (remainder >= d ? 1 : 0);
}

} // namespace ravenemu::nds
