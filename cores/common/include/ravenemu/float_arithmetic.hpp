#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

// Calcul flottant IEEE 754 avec les quatre arrondis des processeurs émulés et le
// relevé des résultats inexacts : FPU du VR4300 (N64), VFP de l'ARM11 (3DS).
// L'hôte ne sert qu'à arrondir au plus près, ce que C++ garantit partout ;
// l'écart exact avec le vrai résultat est ensuite calculé, et donne à la fois
// l'inexactitude et les trois autres arrondis. Le mode d'arrondi de l'hôte n'est
// jamais touché, et le résultat est le même partout. À compiler avec
// -ffp-contract=off : une opération fusionnée fausserait l'écart.
namespace ravenemu::floating {

enum class Rounding : std::uint8_t { nearest = 0, toward_zero = 1, up = 2, down = 3 };

template <class F>
using Bits = std::conditional_t<sizeof(F) == 4, std::uint32_t, std::uint64_t>;

template <class F>
struct Result {
    F value{};
    bool inexact = false;
    bool overflow = false;
    bool tiny = false; // plus petit que le plus petit nombre normal, et non nul
};

template <class F>
[[nodiscard]] inline bool is_subnormal(F value) noexcept {
    return value != F{0} && std::fabs(value) < std::numeric_limits<F>::min();
}

// Une puissance de deux qui éloigne les calculs intermédiaires des bords du
// format, où l'écart ne serait plus représentable.
inline constexpr double scale_up = 0x1p200;
inline constexpr double small_product = 0x1p-700;

// `error` a le signe de (exact - nearest).
template <class F>
[[nodiscard]] Result<F> finish(F nearest, F error, Rounding rounding) noexcept {
    constexpr F largest = std::numeric_limits<F>::max();
    constexpr F infinite = std::numeric_limits<F>::infinity();
    Result<F> result{nearest, error != F{0}, false, false};
    if (std::isinf(nearest)) {
        // Les opérandes étaient finis : le résultat exact dépasse le format.
        const bool positive = nearest > F{0};
        result.inexact = result.overflow = true;
        if (rounding == Rounding::toward_zero || (rounding == Rounding::down && positive) || (rounding == Rounding::up && !positive)) {
            result.value = positive ? largest : -largest;
        }
        return result;
    }
    const bool shrink = rounding == Rounding::toward_zero;
    if (error > F{0} && (rounding == Rounding::up || (shrink && nearest < F{0}))) result.value = std::nextafter(nearest, infinite);
    if (error < F{0} && (rounding == Rounding::down || (shrink && nearest > F{0}))) result.value = std::nextafter(nearest, -infinite);
    result.overflow = std::isinf(result.value);
    result.tiny = std::fabs(result.value) < std::numeric_limits<F>::min() && (result.value != F{0} || result.inexact);
    return result;
}

template <class F>
[[nodiscard]] Result<F> add(F a, F b, Rounding rounding) noexcept {
    const F sum = a + b;
    if (std::isinf(a) || std::isinf(b)) return {sum};
    // Somme exacte nulle : moins zéro seulement en arrondissant vers le bas.
    if (sum == F{0} && a != F{0}) return {rounding == Rounding::down ? -F{0} : F{0}};
    if (sum == F{0} && std::signbit(a) != std::signbit(b)) return {rounding == Rounding::down ? -F{0} : F{0}};
    if (std::isinf(sum)) return finish(sum, F{0}, rounding);
    const F kept = sum - a;
    const F error = (a - (sum - kept)) + (b - kept);
    return finish(sum, error, rounding);
}

[[nodiscard]] inline Result<float> multiply(float a, float b, Rounding rounding) noexcept {
    const double exact = static_cast<double>(a) * static_cast<double>(b); // 48 bits au plus : exact
    const auto nearest = static_cast<float>(exact);
    if (std::isinf(a) || std::isinf(b)) return {nearest};
    const double error = exact - static_cast<double>(nearest);
    return finish(nearest, error > 0.0 ? 1.0F : error < 0.0 ? -1.0F : 0.0F, rounding);
}

[[nodiscard]] inline Result<double> multiply(double a, double b, Rounding rounding) noexcept {
    const double product = a * b;
    if (std::isinf(a) || std::isinf(b) || a == 0.0 || b == 0.0) return {product};
    if (std::isinf(product)) return finish(product, 0.0, rounding);
    if (product == 0.0) return finish(product, std::signbit(product) ? -1.0 : 1.0, rounding);
    if (std::fabs(product) < small_product) {
        if (std::fabs(b) < std::fabs(a)) std::swap(a, b);
        const double large = (a * scale_up) * b;
        const double residue = std::fma(a * scale_up, b, -large);
        // `large` et son résidu contre le produit arrondi une seule fois.
        const double error = (large - product * scale_up) + residue;
        return finish(product, error, rounding);
    }
    return finish(product, std::fma(a, b, -product), rounding);
}

[[nodiscard]] inline Result<float> divide(float a, float b, Rounding rounding) noexcept {
    const auto quotient = static_cast<float>(static_cast<double>(a) / static_cast<double>(b));
    if (std::isinf(a) || std::isinf(b) || a == 0.0F || b == 0.0F) return {quotient};
    if (std::isinf(quotient)) return finish(quotient, 0.0F, rounding);
    const double rest = static_cast<double>(a) - static_cast<double>(quotient) * static_cast<double>(b);
    const double error = b < 0.0F ? -rest : rest;
    return finish(quotient, error > 0.0 ? 1.0F : error < 0.0 ? -1.0F : 0.0F, rounding);
}

[[nodiscard]] inline Result<double> divide(double a, double b, Rounding rounding) noexcept {
    const double quotient = a / b;
    if (std::isinf(a) || std::isinf(b) || a == 0.0 || b == 0.0) return {quotient};
    if (std::isinf(quotient)) return finish(quotient, 0.0, rounding);
    // Le reste a - q·b tient dans un double tant que `a` n'est pas minuscule.
    const bool small = std::fabs(a) < small_product;
    const double dividend = small ? a * scale_up : a;
    const double divided = small ? quotient * scale_up : quotient;
    const double rest = std::fma(-divided, b, dividend);
    return finish(quotient, b < 0.0 ? -rest : rest, rounding);
}

[[nodiscard]] inline Result<float> square_root(float value, Rounding rounding) noexcept {
    const auto root = static_cast<float>(std::sqrt(static_cast<double>(value)));
    if (std::isinf(value) || value == 0.0F) return {root};
    const double error = static_cast<double>(value) - static_cast<double>(root) * static_cast<double>(root);
    return finish(root, error > 0.0 ? 1.0F : error < 0.0 ? -1.0F : 0.0F, rounding);
}

[[nodiscard]] inline Result<double> square_root(double value, Rounding rounding) noexcept {
    const double root = std::sqrt(value);
    if (std::isinf(value) || value == 0.0) return {root};
    const bool small = value < small_product;
    const double scaled_root = small ? root * 0x1p100 : root;
    return finish(root, std::fma(-scaled_root, scaled_root, small ? value * scale_up : value), rounding);
}

[[nodiscard]] inline Result<float> narrow(double value, Rounding rounding) noexcept {
    const auto nearest = static_cast<float>(value);
    if (std::isinf(value)) return {nearest};
    const double error = value - static_cast<double>(nearest);
    return finish(nearest, error > 0.0 ? 1.0F : error < 0.0 ? -1.0F : 0.0F, rounding);
}

// Entier vers flottant. L'appelant borne `value` à 55 bits.
template <class F>
[[nodiscard]] Result<F> from_integer(std::int64_t value, Rounding rounding) noexcept {
    const F nearest = static_cast<F>(value);
    const auto error = value - static_cast<std::int64_t>(nearest);
    return finish(nearest, error > 0 ? F{1} : error < 0 ? F{-1} : F{0}, rounding);
}

// Flottant vers entier, sans vérifier que le résultat tient dans un entier.
template <class F>
[[nodiscard]] F to_integral(F value, Rounding rounding) noexcept {
    switch (rounding) {
    case Rounding::toward_zero: return std::trunc(value);
    case Rounding::up: return std::ceil(value);
    case Rounding::down: return std::floor(value);
    default: break;
    }
    const F lower = std::floor(value);
    const F fraction = value - lower;
    if (fraction < F{0.5}) return lower;
    if (fraction > F{0.5}) return lower + F{1};
    return std::fmod(lower, F{2}) == F{0} ? lower : lower + F{1};
}

} // namespace ravenemu::floating
