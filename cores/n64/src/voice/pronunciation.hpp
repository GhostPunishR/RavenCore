#pragma once

#include "voice/phone.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Ce qu'un jeu envoie au micro pour chaque mot, traduit en sons. L'appareil
// américain reçoit des numéros de sons, le japonais des kanas en Shift-JIS.
namespace ravenemu::n64 {

using Pronunciation = std::vector<Phone>;

// Vide si un numéro ou un caractère n'existe pas.
[[nodiscard]] Pronunciation from_sound_codes(std::span<const std::uint16_t> codes);
[[nodiscard]] Pronunciation from_kana(std::span<const std::uint16_t> characters);

// De quoi lire un mot à l'écran : « pi-ka-tchou » devient « peekuhchoo ».
[[nodiscard]] std::string spelling(const Pronunciation& word);

} // namespace ravenemu::n64
