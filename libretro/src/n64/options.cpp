#include "n64/options.hpp"

#include "common/core_options.hpp"
#include "common/frontend.hpp"

#include <array>
#include <string_view>
#include <vector>

namespace ravenemu::libretro::n64_options {

namespace {

using ravenemu::n64::Accessory;
using ravenemu::n64::SaveType;

constexpr std::array<const char*, 4> accessory_keys{
    "ravenemu_n64_accessory_1", "ravenemu_n64_accessory_2", "ravenemu_n64_accessory_3", "ravenemu_n64_accessory_4"};

struct Chip { std::string_view value; SaveType type; };
constexpr std::array<Chip, 4> chips{{
    {"eeprom_4k", SaveType::eeprom_4k}, {"eeprom_16k", SaveType::eeprom_16k}, {"sram", SaveType::sram}, {"flash", SaveType::flash},
}};

} // namespace

void declare() {
    static const std::vector<OptionChoice> accessories{
        {"auto", "Automatique"}, {"controller_pak", "Controller Pak"}, {"rumble_pak", "Rumble Pak"}, {"transfer_pak", "Transfer Pak"}, {"none", "Aucun"}};
    static const char* const accessory_info =
        "Le Controller Pak garde les sauvegardes de certains jeux ; le Rumble Pak fait vibrer la manette ; le Transfer Pak lit une "
        "cartouche Game Boy. Automatique : un Transfer Pak si une cartouche a été chargée pour cette manette, un Controller Pak "
        "sinon. Appliqué en jeu, comme si on changeait l'accessoire.";
    static const std::array<OptionSpec, 7> specs{{
        {accessory_keys[0], "Accessoire de la manette 1", accessory_info, "input", accessories},
        {accessory_keys[1], "Accessoire de la manette 2", accessory_info, "input", accessories},
        {accessory_keys[2], "Accessoire de la manette 3", accessory_info, "input", accessories},
        {accessory_keys[3], "Accessoire de la manette 4", accessory_info, "input", accessories},
        {"ravenemu_n64_voice_unit", "Micro (VRU)",
         "L'appareil de « Hey You, Pikachu! », à la place de la manette 4. Automatique : pour les jeux qui s'en servent. Sans micro, "
         "tenir R3 et chercher un mot avec la croix : il est dit au relâchement, dès que le jeu écoute.",
         "input",
         {{"auto", "Automatique"}, {"enabled", "Branché"}, {"disabled", "Absent"}}},
        {"ravenemu_n64_save_type", "Puce de sauvegarde",
         "La puce de la cartouche. Automatique convient presque toujours ; à changer pour un jeu qui ne sauvegarde pas. Appliqué au "
         "chargement du jeu.",
         "system",
         {{"auto", "Automatique"}, {"eeprom_4k", "EEPROM 4 Kbit"}, {"eeprom_16k", "EEPROM 16 Kbit"}, {"sram", "SRAM"},
          {"flash", "FlashRAM"}}},
        {"ravenemu_n64_expansion_pak", "Expansion Pak",
         "8 Mio de mémoire au lieu de 4 : certains jeux l'exigent, d'autres en affichent plus. Appliqué au chargement du jeu ; un état "
         "ne se relit qu'avec le même réglage.",
         "system",
         {{"enabled", "Présent"}, {"disabled", "Absent"}}},
    }};
    static const std::array<retro_core_option_v2_category, 3> categories{{
        {"input", "Manettes", "Ce qui est branché dans chaque manette."},
        {"system", "Système", "La cartouche et la mémoire, réglées au chargement du jeu."},
        {nullptr, nullptr, nullptr},
    }};
    declare_options(specs, categories);
}

Accessory accessory(std::size_t port, bool has_game_pak) {
    const char* const key = accessory_keys.at(port);
    if (option_is(key, "rumble_pak")) return Accessory::rumble_pak;
    if (option_is(key, "controller_pak")) return Accessory::controller_pak;
    if (option_is(key, "transfer_pak")) return Accessory::transfer_pak;
    if (option_is(key, "none")) return Accessory::none;
    return has_game_pak ? Accessory::transfer_pak : Accessory::controller_pak;
}

VoiceUnit voice_unit() {
    if (option_is("ravenemu_n64_voice_unit", "enabled")) return VoiceUnit::present;
    if (option_is("ravenemu_n64_voice_unit", "disabled")) return VoiceUnit::absent;
    return VoiceUnit::automatic;
}

SaveType save_type() {
    if (const char* value = option("ravenemu_n64_save_type"))
        for (const auto& chip : chips)
            if (chip.value == value) return chip.type;
    return SaveType::automatic;
}

bool expansion_pak() { return !option_is("ravenemu_n64_expansion_pak", "disabled"); }

bool updated() {
    bool changed = false;
    return env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &changed) && changed;
}

} // namespace ravenemu::libretro::n64_options
