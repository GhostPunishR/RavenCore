#pragma once

#include "memory/memory_timing.hpp"

#include <cstdint>

// Bloc de mémoire où un processeur lit ses instructions : tant qu'il n'en sort
// pas, chaque lecture se passe de chercher la région et son temps d'accès. Le
// bus ouvre le bloc à la première lecture ; ce qui change la carte mémoire
// (CP15, WRAMCNT, état rechargé) le referme.
namespace ravenemu::nds {

template <typename Costs>
struct CodeWindow {
    const std::uint8_t* at{};
    std::uint32_t start{};
    std::uint32_t size{};  // 0 : fermé
    Region region{Region::none};
    Costs costs{};

    // Position dans le bloc ; en dehors, elle vaut au moins `size`.
    [[nodiscard]] std::uint32_t offset(std::uint32_t address) const noexcept { return address - start; }
    void close() noexcept { size = 0; }
};

} // namespace ravenemu::nds
