#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Le TLB du VR4300 : 32 entrées, chacune traduisant une paire de pages voisines
// de 4 Kio à 16 Mio.
namespace ravenemu::n64 {

struct TlbEntry {
    std::uint32_t page_mask = 0;
    std::uint64_t high = 0; // région, numéro de page double, espace (ASID)
    std::uint32_t low[2] = {0, 0};
    bool global = false;

    template <class Archive>
    void serialize(Archive& archive) { archive(page_mask, high, low[0], low[1], global); }
};

struct TlbTranslation {
    bool found = false;
    bool valid = false;
    bool writable = false;
    std::uint32_t physical = 0;
};

class Tlb {
public:
    static constexpr std::size_t entry_count = 32;
    static constexpr std::uint32_t no_match = 0x80000000;

    [[nodiscard]] const TlbEntry& entry(std::uint32_t index) const noexcept { return entries_[index % entry_count]; }
    void write(std::uint32_t index, std::uint32_t page_mask, std::uint64_t high, std::uint32_t low0, std::uint32_t low1) noexcept;

    // `high` : le registre EntryHi. Rend l'indice de l'entrée, ou `no_match`.
    [[nodiscard]] std::uint32_t probe(std::uint64_t high) const noexcept;
    [[nodiscard]] TlbTranslation translate(std::uint64_t address, std::uint8_t space) const noexcept;

    template <class Archive>
    void serialize(Archive& archive) { archive(entries_); }

private:
    [[nodiscard]] static bool matches(const TlbEntry& entry, std::uint64_t address, std::uint8_t space) noexcept;

    // Une entrée jamais écrite ne traduit rien : sa région vaut 2, celle des
    // adresses sans TLB.
    static constexpr std::array<TlbEntry, entry_count> unused_entries() noexcept {
        std::array<TlbEntry, entry_count> entries{};
        for (auto& entry : entries) entry.high = 0x8000000000000000ULL;
        return entries;
    }

    std::array<TlbEntry, entry_count> entries_ = unused_entries();
};

} // namespace ravenemu::n64
