#include "modules/relocation.hpp"

namespace ravenemu::n3ds {
namespace {

constexpr Result unknown_type = result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::ro, 0x22);
constexpr Result out_of_reach = result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::ro, 0x23);
static_assert(unknown_type == 0xd901'2c22 && out_of_reach == 0xd901'2c23);

// Une branche va jusqu'à `reach` octets en avant ou en arrière.
[[nodiscard]] constexpr bool reaches(std::uint32_t distance, std::uint32_t reach) noexcept {
    return distance < reach || 0U - distance < reach;
}
constexpr std::uint32_t arm_reach = 32U << 20U;
constexpr std::uint32_t thumb_reach = 4U << 20U;

} // namespace

Result relocate(const Relocation& relocation, std::uint32_t& word) noexcept {
    const auto [type, place, symbol, addend] = relocation;
    const auto distance = symbol + addend - place;
    const bool thumb = (symbol & 1U) != 0;
    switch (type) {
    case RelocationType::none: return result::success;
    case RelocationType::absolute:
    case RelocationType::target: word = symbol + addend; return result::success;
    case RelocationType::relative: word = distance; return result::success;
    case RelocationType::exception_table: word = (symbol & 0x7fff'ffffU) + addend - place; return result::success;
    case RelocationType::call:
        if (!reaches(symbol - place, arm_reach)) return out_of_reach;
        // BLX vers du Thumb : le bit 24 vise le demi-mot du haut.
        word = (thumb ? 0xfa00'0000U | (distance >> 1U & 1U) << 24U : 0xeb00'0000U) | (distance >> 2U & 0x00ff'ffffU);
        return result::success;
    case RelocationType::jump:
        if (thumb || !reaches(symbol - place, arm_reach)) return out_of_reach;
        word = (word & 0xff00'0000U) | (distance >> 2U & 0x00ff'ffffU);
        return result::success;
    case RelocationType::thumb_call: {
        if (!reaches(symbol - place, thumb_reach)) return out_of_reach;
        // BLX compte depuis une adresse multiple de quatre.
        const auto reach = thumb ? distance : (distance + 2U) & ~3U;
        const auto high = 0xf000U | (reach >> 12U & 0x7ffU);
        const auto low = (thumb ? 0xf800U : 0xe800U) | (reach >> 1U & 0x7ffU);
        word = low << 16U | high;  // la première instruction est à l'adresse la plus basse
        return result::success;
    }
    }
    return unknown_type;
}

} // namespace ravenemu::n3ds
