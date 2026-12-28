#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

// Pays, dans la numérotation de la console (3dbrew, « Country Code List »).
namespace ravenemu::n3ds {

// Deux lettres par pays, d'après la norme ISO 3166 ; deux espaces pour un numéro libre.
inline constexpr std::string_view country_codes =
    "  JP            AIAGARAWBSBBBZBOBRVGCAKYCLCOCRDMDOECSVGFGDGPGTGYHTHNJMMQMXMSANNIPAPYPEKNLCVCSRTTTCUS"
    "UYVIVE                      ALAUATBEBABWBGHRCYCZDKEEFIFRDEGRHUISIEITLVLSLILTLUMKMTMEMZNANLNZNOPLPTRO"
    "RURSSKSIZAESSZSECHTRGBZMZWAZMRMLNETDSDERDJSOADGIGGIMJEMCTW              KR              HKMO        "
    "    IDSGTHPHMY      CN              AEINEGOMQAKWSASYBHJO            SMVABM";

inline constexpr std::uint32_t country_count = country_codes.size() / 2;

[[nodiscard]] constexpr std::optional<std::string_view> country_code(std::uint32_t number) noexcept {
    if (number >= country_count || country_codes[number * 2] == ' ') return std::nullopt;
    return country_codes.substr(number * 2, 2);
}
[[nodiscard]] constexpr std::optional<std::uint32_t> country_number(std::string_view code) noexcept {
    for (std::uint32_t number = 0; number < country_count; ++number)
        if (country_code(number) == code) return number;
    return std::nullopt;
}

} // namespace ravenemu::n3ds
