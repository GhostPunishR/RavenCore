#pragma once

#include "ppu/raster/drawing_forecast.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Quand deux fils se partagent les lignes d'une image, ce qu'ils font peut se
// croiser : une texture prise dans ce que l'autre vient de tracer, une image
// posée sur une autre. Cette classe suit les commandes et dit où les deux fils
// doivent se retrouver, et lesquelles un seul doit tracer en entier.
namespace ravenemu::n64 {

struct DrawingOrder {
    bool meeting = false; // tout ce qui précède est fini avant de commencer
    bool alone = false;   // une figure que le premier fil trace seul
};

class DrawingPartition {
public:
    explicit DrawingPartition(std::size_t memory_bytes) : drawn_(memory_bytes / block_size), loaded_(memory_bytes / block_size) {}

    // `forecast` vient de prendre en compte la commande.
    [[nodiscard]] DrawingOrder follow(const DrawingForecast& forecast) noexcept;

private:
    static constexpr std::uint32_t block_size = 256;
    static constexpr std::uint32_t address_space = 0x01000000;

    // Octets touchés depuis la dernière rencontre.
    struct Range {
        std::uint32_t first = ~0U;
        std::uint32_t end = 0;

        void add(const MemoryArea& area) noexcept;
        [[nodiscard]] bool overlaps(const Range& other) const noexcept { return first < other.end && other.first < end; }
    };

    [[nodiscard]] bool meets(std::span<const std::uint32_t> blocks, const MemoryArea& area) const noexcept;
    void mark(std::vector<std::uint32_t>& blocks, const MemoryArea& area) noexcept;

    // Pour chaque bloc, la dernière rencontre après laquelle on y a tracé, ou lu
    // une texture.
    std::vector<std::uint32_t> drawn_;
    std::vector<std::uint32_t> loaded_;
    std::uint32_t meeting_ = 1;
    DrawingTarget target_;
    Range color_;
    Range depth_;
    bool after_isolated_ = false;
};

} // namespace ravenemu::n64
