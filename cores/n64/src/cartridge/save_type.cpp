#include "cartridge/save_type.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace ravenemu::n64 {
namespace {

// Les deux lettres du milieu du code d'un jeu, les mêmes dans toutes les régions.
constexpr std::array<std::string_view, 13> games_with_16k_eeprom{
    "B7", // Banjo-Tooie
    "FU", // Conker's Bad Fur Day
    "CW", // Cruis'n World
    "CZ", // Custom Robo V2
    "DO", // Donkey Kong 64
    "MX", // Excitebike 64
    "NB", // Kobe Bryant in NBA Courtside
    "MV", // Mario Party 3
    "M8", // Mario Tennis
    "PD", // Perfect Dark
    "RZ", // Ridge Racer 64
    "EP", // Star Wars Episode I: Racer
    "YS", // Yoshi's Story
};

// La convention « ED » : ces deux lettres à la place du code du jeu, et le type
// dans la moitié haute de l'octet 0x3F.
SaveType homebrew_save_type(std::uint8_t setting) noexcept {
    switch (setting >> 4U) {
    case 1: return SaveType::eeprom_4k;
    case 2: return SaveType::eeprom_16k;
    case 3: // 256 Kbit
    case 4: // 768 Kbit, trois bancs
    case 6: // 1 Mbit
        return SaveType::sram;
    case 5: return SaveType::flash;
    default: return SaveType::none;
    }
}

} // namespace

SaveType declared_save_type(const Rom& rom) noexcept {
    if (!rom.present()) return SaveType::none;
    const auto image = rom.bytes();
    if (image[0x3C] == 'E' && image[0x3D] == 'D') return homebrew_save_type(image[0x3F]);
    const std::array<char, 2> code{static_cast<char>(image[0x3C]), static_cast<char>(image[0x3D])};
    const std::string_view game{code.data(), code.size()};
    const bool large = std::find(games_with_16k_eeprom.begin(), games_with_16k_eeprom.end(), game) != games_with_16k_eeprom.end();
    return large ? SaveType::eeprom_16k : SaveType::automatic;
}

} // namespace ravenemu::n64
