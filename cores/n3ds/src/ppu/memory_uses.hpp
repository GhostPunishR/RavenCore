#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Zones de mémoire dont un tracé se sert. Elles disent quels tracés peuvent avancer
// ensemble et lesquels doivent attendre la fin des précédents.
namespace ravenemu::n3ds {

struct MemoryUse {
    std::uint64_t begin{}, end{};  // adresses physiques, fin exclue
    std::uint32_t layout{};        // rangement des pixels d'une image dessinée ; 0 pour une lecture
    bool written{};

    [[nodiscard]] bool overlaps(const MemoryUse& other) const noexcept { return begin < other.end && other.begin < end; }
    // Dans deux images rangées de même, un pixel a les mêmes octets : ses tracés restent
    // dans l'ordre. Ailleurs, un octet peut appartenir à deux pixels éloignés.
    [[nodiscard]] bool conflicts(const MemoryUse& other) const noexcept {
        if (!overlaps(other) || (!written && !other.written)) return false;
        return layout == 0 || layout != other.layout || begin != other.begin;
    }
    bool operator==(const MemoryUse&) const = default;
};

class MemoryUses {
public:
    void clear() noexcept { uses_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return uses_.size(); }
    void add(const MemoryUse& use) {
        if (use.begin < use.end && std::ranges::find(uses_, use) == uses_.end()) uses_.push_back(use);
    }
    void add(const MemoryUses& others) {
        for (const auto& use : others.uses_) add(use);
    }
    void add_written(const MemoryUses& others) {
        for (const auto& use : others.uses_)
            if (use.written) add(use);
    }

    [[nodiscard]] bool conflicts(const MemoryUses& others) const noexcept {
        return std::ranges::any_of(uses_, [&](const MemoryUse& use) {
            return std::ranges::any_of(others.uses_, [&](const MemoryUse& other) { return use.conflicts(other); });
        });
    }
    // Une de ces zones en gêne une autre : l'image dessinée sert aussi de texture, ou la
    // couleur et la profondeur se recouvrent.
    [[nodiscard]] bool conflicts_within() const noexcept {
        for (std::size_t first = 0; first < uses_.size(); ++first)
            for (auto second = first + 1; second < uses_.size(); ++second)
                if (uses_[first].conflicts(uses_[second])) return true;
        return false;
    }

private:
    std::vector<MemoryUse> uses_;
};

} // namespace ravenemu::n3ds
