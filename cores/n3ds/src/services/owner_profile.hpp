#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Propriétaire de la console, tel que ses réglages et ses services le présentent.
namespace ravenemu::n3ds {

inline constexpr std::string_view owner_name = "Raven";
// Dernière version du contrat d'utilisation : aucune mise à jour ne le redemande.
inline constexpr std::array<std::uint8_t, 2> accepted_agreement{0xff, 0xff};

// Son nom en UTF-16, complété par des zéros.
template <std::size_t Bytes>
[[nodiscard]] constexpr std::array<std::uint8_t, Bytes> owner_name_utf16() noexcept {
    static_assert(owner_name.size() * 2 < Bytes);
    std::array<std::uint8_t, Bytes> text{};
    for (std::size_t index = 0; index < owner_name.size(); ++index) text[index * 2] = static_cast<std::uint8_t>(owner_name[index]);
    return text;
}

} // namespace ravenemu::n3ds
