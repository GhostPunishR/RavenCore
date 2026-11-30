#pragma once

#include <cstdint>

// Division entière par un diviseur commun à plusieurs quotients (le rendu 3D
// en fait six par point, toutes par le même nombre) : une multiplication par
// l'inverse en double, puis une correction exacte. Choix de RavenCore, pour la
// vitesse ; le résultat est celui de `/` (tronqué vers zéro), au bit près.
namespace ravenemu::nds {

// Quotient de n par d > 0, d'après `inverse` = 1.0 / d. L'approximation est
// à moins d'une unité près tant que |n / d| reste sous 2^50 : la correction
// d'une unité, au plus, la rend exacte.
constexpr std::int64_t divide(std::int64_t n, std::int64_t d, double inverse) noexcept {
    auto quotient = static_cast<std::int64_t>(static_cast<double>(n) * inverse);
    const auto remainder = n - quotient * d;
    if (n >= 0) {
        if (remainder < 0) --quotient;
        else if (remainder >= d) ++quotient;
    } else {
        if (remainder > 0) ++quotient;
        else if (remainder <= -d) --quotient;
    }
    return quotient;
}

} // namespace ravenemu::nds
