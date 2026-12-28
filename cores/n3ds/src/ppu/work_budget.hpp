#pragma once

#include <algorithm>
#include <cstdint>

// Travail qu'une liste de commandes peut encore demander, à peu près en instructions
// de programme et en pixels. Une liste abîmée ne bloque ainsi jamais l'hôte : une fois
// tout dépensé, plus rien n'est dessiné.
namespace ravenemu::n3ds {

struct WorkBudget {
    std::uint64_t left{};

    [[nodiscard]] bool spent() const noexcept { return left == 0; }
    void spend(std::uint64_t work) noexcept { left -= std::min(left, work); }
};

} // namespace ravenemu::n3ds
