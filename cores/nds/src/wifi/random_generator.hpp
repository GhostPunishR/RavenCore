#pragma once

#include "machine/scheduler.hpp"

#include <array>
#include <cstdint>

// W_RANDOM (GBATEK, « DS Wifi Control ») : 11 bits, avancés à chaque cycle
// système par X = (X ET 1) OU EXCLUSIF (X ROL 1), d'une rotation sur 11 bits ;
// la suite parcourt 5FDh valeurs puis recommence. Une lecture rend la valeur
// verrouillée à la lecture précédente, puis verrouille la valeur courante.
// Sans état propre : la valeur courante se déduit de la date. Le verrou
// avancé de 4 cycles que GBATEK observe de loin en loin n'est pas reproduit.
namespace ravenemu::nds::wifi {

constexpr std::uint16_t random_step(std::uint16_t x) noexcept {
    const unsigned value = x;
    const auto rotated = ((value << 1U) | (value >> 10U)) & 0x7ffU;
    return static_cast<std::uint16_t>((value & 1U) ^ rotated);
}

class RandomGenerator {
public:
    static constexpr unsigned period = 0x5fd;

    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(latch_);
    }

    std::uint16_t read(Cycles now) noexcept {
        const auto value = latch_;
        latch_ = sequence[now % period];
        return value;
    }

private:
    static constexpr std::uint16_t first = 0x7ff;
    // Valeur au cycle n, n de 0 à period - 1.
    static constexpr std::array<std::uint16_t, period> sequence = [] {
        std::array<std::uint16_t, period> values{};
        auto x = first;
        for (auto& value : values) {
            value = x;
            x = random_step(x);
        }
        return values;
    }();

    std::uint16_t latch_{first};
};

} // namespace ravenemu::nds::wifi
