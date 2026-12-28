#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

// Pages libres d'une région de la mémoire physique.
namespace ravenemu::n3ds {

class PageAllocator {
public:
    struct Range {
        std::uint32_t begin;
        std::uint32_t size;
    };

    // Adresses et tailles en pages entières.
    PageAllocator(std::uint32_t begin, std::uint32_t size) : free_{{begin, size}} {}

    // D'un seul tenant, à la première place libre en partant du bas.
    std::optional<std::uint32_t> allocate(std::uint32_t size);
    // À cette adresse précise ; faux si une page n'y est pas libre.
    bool reserve(std::uint32_t begin, std::uint32_t size);
    // En autant de morceaux qu'il faut, en partant du haut ; vide s'il manque de la
    // place. Le bas reste ainsi aux allocations d'un seul tenant.
    std::vector<Range> allocate_scattered(std::uint32_t size);
    void release(std::uint32_t begin, std::uint32_t size);

    [[nodiscard]] std::uint32_t available() const noexcept;

    // La région, elle, vient du programme : `within` la vérifie après une lecture.
    template <class Archive>
    void serialize(Archive& archive) {
        archive.table(free_, 0x1'0000, [&archive](std::uint32_t& begin, std::uint32_t& size) { archive(begin, size); });
    }
    // Des pages entières de cette région, dont aucune n'est libre deux fois.
    [[nodiscard]] bool within(std::uint32_t begin, std::uint32_t size) const noexcept;

private:
    std::map<std::uint32_t, std::uint32_t> free_;  // début, taille ; jamais deux voisines
};

} // namespace ravenemu::n3ds
