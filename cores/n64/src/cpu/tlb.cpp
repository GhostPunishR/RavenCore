#include "cpu/tlb.hpp"

namespace ravenemu::n64 {
namespace {

// Bits d'une adresse comparés : la région (63 et 62) et le numéro de page
// double (39 à 13). Les bits 40 à 61 ne comptent pas.
constexpr std::uint64_t compared_bits = 0xC00000FFFFFFE000ULL;

} // namespace

void Tlb::write(std::uint32_t index, std::uint32_t page_mask, std::uint64_t high, std::uint32_t low0, std::uint32_t low1) noexcept {
    // Le masque se règle par paires de bits, et seul le bit haut de chacune compte.
    const std::uint32_t upper_bits = page_mask & 0x01554000U;
    const std::uint32_t pairs = upper_bits | (upper_bits >> 1U);
    auto& entry = entries_[index % entry_count];
    entry.page_mask = pairs;
    entry.high = high & ~static_cast<std::uint64_t>(pairs);
    entry.global = (low0 & low1 & 1U) != 0;
    entry.low[0] = (low0 & 0x03FFFFFEU) | (entry.global ? 1U : 0U);
    entry.low[1] = (low1 & 0x03FFFFFEU) | (entry.global ? 1U : 0U);
}

bool Tlb::matches(const TlbEntry& entry, std::uint64_t address, std::uint8_t space) noexcept {
    const auto compared = compared_bits & ~static_cast<std::uint64_t>(entry.page_mask);
    if (((entry.high ^ address) & compared) != 0) return false;
    return entry.global || (entry.high & 0xFFU) == space;
}

std::uint32_t Tlb::probe(std::uint64_t high) const noexcept {
    for (std::uint32_t index = 0; index < entry_count; ++index) {
        if (matches(entries_[index], high, static_cast<std::uint8_t>(high))) return index;
    }
    return no_match;
}

TlbTranslation Tlb::translate(std::uint64_t address, std::uint8_t space) const noexcept {
    for (const auto& entry : entries_) {
        if (!matches(entry, address, space)) continue;
        // Le masque couvre la paire ; le bit juste au-dessus d'une page choisit
        // laquelle des deux.
        const std::uint32_t pair_mask = entry.page_mask | 0x1FFFU;
        const std::uint32_t page_mask = pair_mask >> 1U;
        const auto offset = static_cast<std::uint32_t>(address) & page_mask;
        const auto low = entry.low[(static_cast<std::uint32_t>(address) & (page_mask + 1U)) != 0 ? 1 : 0];
        const std::uint32_t frame = (low << 6U) & ~page_mask;
        return {true, (low & 2U) != 0, (low & 4U) != 0, frame | offset};
    }
    return {};
}

} // namespace ravenemu::n64
