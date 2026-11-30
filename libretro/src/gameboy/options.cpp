#include "gameboy/options.hpp"

#include "gameboy/sensors.hpp"

#include <optional>
#include <string>

namespace ravenemu::libretro {

// Core options, labelled in French and sorted in categories by a frontend
// that knows options v2; an older one gets the plain « Label; a|b|c » list.
// The first choice is the default.
struct OptionChoice { const char* value; const char* label; };
struct OptionSpec {
    const char* key;
    const char* label;
    const char* info;
    const char* category;
    std::vector<OptionChoice> choices;
};
OptionSpec lcd_option(const char* key, const char* info) {
    return {key, "Correction des couleurs LCD", info, "video", {{"disabled", "Désactivée"}, {"enabled", "Activée"}}};
}
const std::vector<OptionSpec> option_specs{
    {RAVENEMU_OPTION("frame_blending"), "Mélange d'images",
     "Atténue le scintillement des jeux qui alternent deux images, comme le faisait l'écran de la console.", "video",
     {{"disabled", "Désactivé"}, {"mix", "Mélange des deux dernières images"}, {"ghosting", "Rémanence de l'écran LCD"}}},
    {RAVENEMU_OPTION("opposing_directions"), "Directions opposées",
     "Haut et bas, ou gauche et droite, ensemble : impossible sur la croix de la console, et certains jeux "
     "plantent. Bloquées, aucune des deux n'est transmise.", "input",
     {{"blocked", "Bloquées"}, {"allowed", "Autorisées"}}},
#if defined(RAVENEMU_LIBRETRO_GBA)
    {RAVENEMU_OPTION("device_sensors"), "Capteurs de l'appareil",
     "Yoshi Topsy-Turvy et Koro Koro Puzzle (inclinaison), WarioWare: Twisted! (rotation) : l'accéléromètre et le "
     "gyroscope du téléphone ou de la manette, s'il en a, s'ajoutent au stick gauche. À plat, l'appareil n'est "
     "pas incliné.", "input",
     {{"enabled", "Utilisés s'il y en a"}, {"disabled", "Stick gauche seul"}}},
#else
    {RAVENEMU_OPTION("device_sensors"), "Capteurs de l'appareil",
     "Cartouches à accéléromètre (Kirby Tilt 'n' Tumble, Command Master) : celui du téléphone ou de la manette, "
     "s'il en a, s'ajoute au stick gauche. À plat, l'appareil n'est pas incliné.", "input",
     {{"enabled", "Utilisés s'il y en a"}, {"disabled", "Stick gauche seul"}}},
#endif
#if !defined(RAVENEMU_LIBRETRO_GBA)
    {RAVENEMU_OPTION("boot_rom"), "Boot ROM",
     "Appliquée au chargement du jeu, si son fichier est dans le dossier système : dmg_boot.bin ou gb_bios.bin "
     "(Game Boy), cgb_boot.bin ou gbc_bios.bin (Game Boy Color), agb_boot.bin (Game Boy Advance).", "system",
     {{"enabled", "Utilisée si présente"}, {"disabled", "Non utilisée"}}},
#endif
#if defined(RAVENEMU_LIBRETRO_GBC)
    {"ravenemu_gbc_hardware", "Console émulée",
     "Appliquée au chargement du jeu. Game Boy Color : les jeux Game Boy y prennent des couleurs, comme sur la "
     "console. Game Boy Advance : de même, et les jeux qui la reconnaissent débloquent leurs bonus (Zelda Oracle, "
     "Shantae…). Selon le jeu : un jeu Game Boy sur la Game Boy, un jeu Game Boy Color sur la Game Boy Color, ou "
     "sur la Game Boy Advance. Game Boy : les jeux réservés à la Game Boy Color sont refusés.", "system",
     {{"gbc", "Game Boy Color"}, {"gba", "Game Boy Advance"},
      {"auto", "Selon le jeu : Game Boy ou Game Boy Color"}, {"auto_gba", "Selon le jeu : Game Boy ou Game Boy Advance"},
      {"gb", "Game Boy"}}},
    {"ravenemu_gbc_palette", "Palette", "Teintes des jeux sur la Game Boy.", "video",
     {{"dmg", "Vert (Game Boy)"}, {"pocket", "Gris (Game Boy Pocket)"}, {"gray", "Gris neutre"}}},
    lcd_option("ravenemu_gbc_color_correction",
               "Game Boy Color et Advance : adoucit les couleurs vives pour imiter l'écran réfléchissant de la "
               "console."),
    {"ravenemu_gbc_dmg_colors", "Couleurs des jeux Game Boy",
     "Sur la Game Boy Color ou Advance, sans boot ROM. Comme sur la GBC : celles que sa boot ROM choisit d'après "
     "le titre du jeu (Pokémon Rouge en rouge…). Les autres choix sont ceux des touches tenues pendant son logo.",
     "video",
     {{"auto", "Comme sur la GBC"}, {"grayscale", "Gris"}, {"up", "Haut : brun"}, {"a_up", "A + Haut : rouge"},
      {"b_up", "B + Haut : sépia"}, {"left", "Gauche : bleu"}, {"a_left", "A + Gauche : bleu-violet"},
      {"b_left", "B + Gauche : gris"}, {"down", "Bas : pastel"}, {"a_down", "A + Bas : jaune et rouge"},
      {"b_down", "B + Bas : jaune et brun"}, {"right", "Droite : vert et rouge"},
      {"a_right", "A + Droite : vert et bleu"}, {"b_right", "B + Droite : négatif"}}},
#else
    lcd_option("ravenemu_gba_color_correction",
               "Adoucit les couleurs vives pour imiter l'écran réfléchissant de la console."),
    // For games whose cartridge detection fails: the SAVE_RAM size must not
    // change while the frontend holds it, so both apply when a game loads.
    {"ravenemu_gba_save_type", "Type de sauvegarde",
     "Appliqué au chargement du jeu. Auto reconnaît la puce de la cartouche.", "cartridge",
     {{"auto", "Auto"}, {"sram", "SRAM 32 Kio"}, {"flash64", "Flash 64 Kio"}, {"flash128", "Flash 128 Kio"},
      {"eeprom512", "EEPROM 512 octets"}, {"eeprom8k", "EEPROM 8 Kio"}, {"none", "Aucune"}}},
    {"ravenemu_gba_rtc", "Horloge (RTC)", "Appliquée au chargement du jeu.", "cartridge",
     {{"auto", "Auto"}, {"enabled", "Activée"}, {"disabled", "Désactivée"}}},
    {"ravenemu_gba_bios", "BIOS",
     "Appliqué au chargement du jeu. Vrai BIOS : gba_bios.bin (16 Kio) du dossier système, celui d'une console ; "
     "sinon, ou s'il manque, RavenCore répond lui-même aux appels du BIOS. Un état ne se recharge qu'avec le "
     "BIOS qui l'a créé.", "system",
     {{"disabled", "BIOS de RavenCore"}, {"enabled", "Vrai BIOS, avec son animation"},
      {"skip_intro", "Vrai BIOS, sans animation"}}},
    {"ravenemu_gba_solar_light", "Lumière du capteur solaire",
     "Boktai : part du plein soleil que reçoit le capteur de la cartouche, ou la lumière que mesure "
     "l'appareil : rien sous 1000 lux (une pièce éclairée), le plein soleil vers 100 000 lux.", "cartridge",
     {{"50", "50 %"}, {"60", "60 %"}, {"70", "70 %"}, {"80", "80 %"}, {"90", "90 %"}, {"100", "100 %"},
      {"0", "0 %"}, {"10", "10 %"}, {"20", "20 %"}, {"30", "30 %"}, {"40", "40 %"},
      {"sensor", "Capteur de lumière de l'appareil"}}},
#endif
};

void declare_options() {
    unsigned version = 0;
    if (env_cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && version >= 2) {
        static std::array<retro_core_option_v2_category, 5> categories{{
            {"video", "Image", "Couleurs et rendu de l'image."},
            {"input", "Commandes", "Croix, boutons et capteurs."},
            {"system", "Système", "Console émulée, boot ROM et BIOS, appliqués au chargement du jeu."},
            {"cartridge", "Cartouche", "Matériel de la cartouche, quand sa détection se trompe."},
            {nullptr, nullptr, nullptr},
        }};
        static std::vector<retro_core_option_v2_definition> definitions;
        definitions.assign(option_specs.size() + 1, retro_core_option_v2_definition{});
        for (std::size_t index = 0; index < option_specs.size(); ++index) {
            const auto& spec = option_specs[index];
            auto& definition = definitions[index];
            definition.key = spec.key;
            definition.desc = spec.label;
            definition.info = spec.info;
            definition.category_key = spec.category;
            for (std::size_t choice = 0; choice < spec.choices.size(); ++choice)
                definition.values[choice] = {spec.choices[choice].value, spec.choices[choice].label};
            definition.default_value = spec.choices.front().value;
        }
        retro_core_options_v2 options{categories.data(), definitions.data()};
        if (env_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &options)) return;
    }
    static std::vector<std::string> texts;
    static std::vector<retro_variable> variables;
    texts.clear();
    variables.clear();
    for (const auto& spec : option_specs) {
        std::string text = std::string(spec.label) + "; ";
        for (std::size_t choice = 0; choice < spec.choices.size(); ++choice)
            text += (choice ? "|" : "") + std::string(spec.choices[choice].value);
        texts.push_back(std::move(text));
    }
    for (std::size_t index = 0; index < option_specs.size(); ++index)
        variables.push_back({option_specs[index].key, texts[index].c_str()});
    variables.push_back({nullptr, nullptr});
    env_cb(RETRO_ENVIRONMENT_SET_VARIABLES, variables.data());
}

const char* option(const char* key) {
    retro_variable variable{key, nullptr};
    return env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &variable) ? variable.value : nullptr;
}
bool option_is(const char* key, std::string_view value) {
    const char* current = option(key);
    return current && value == current;
}
// Image and input options: read when a game loads, and again whenever they change.
void read_live_options() {
#if defined(RAVENEMU_LIBRETRO_GBC)
    // The palette for the games on the Game Boy, the correction for those in color.
    shades = option_is("ravenemu_gbc_palette", "pocket") ? pocket_shades
           : option_is("ravenemu_gbc_palette", "gray")   ? gray_shades
                                                        : dmg_shades;
    lcd_correction = option_is("ravenemu_gbc_color_correction", "enabled");
#else
    lcd_correction = option_is("ravenemu_gba_color_correction", "enabled");
#endif
    const auto previous = blending;
    blending = option_is(RAVENEMU_OPTION("frame_blending"), "mix")        ? Blending::mix
             : option_is(RAVENEMU_OPTION("frame_blending"), "ghosting") ? Blending::ghosting
                                                                         : Blending::off;
    if (blending != previous) blend_history.clear();
    opposing_allowed = option_is(RAVENEMU_OPTION("opposing_directions"), "allowed");
}

#if defined(RAVENEMU_LIBRETRO_GBA)
// Boktai's solar sensor: a percentage of full sunlight, 0 to 100. With the
// device's light sensor, 50 % until it answers, or without one.
void apply_solar_option(ravenemu::Core& machine) {
    int percent = 50;
    if (const char* value = option("ravenemu_gba_solar_light")) {
        for (int choice = 0; choice <= 100; choice += 10)
            if (std::string_view(value) == std::to_string(choice)) percent = choice;
    }
    machine.set_solar_light(percent * 255 / 100);
}
#endif
#if defined(RAVENEMU_LIBRETRO_GBC)
// Couleurs des jeux Game Boy sur la Game Boy Color : sans effet sur un jeu GBC
// ni sur la Game Boy, appliquées tout de suite. Les valeurs de l'option suivent
// l'ordre de GbcCompatibilityColors.
void apply_dmg_colors(ravenemu::Core& machine) {
    constexpr std::array<std::string_view, 14> values{"auto", "grayscale", "up", "a_up", "b_up", "left", "a_left",
                                                      "b_left", "down", "a_down", "b_down", "right", "a_right",
                                                      "b_right"};
    static_assert(values.size() == static_cast<std::size_t>(ravenemu::GbcCompatibilityColors::b_right) + 1);
    auto colors = ravenemu::GbcCompatibilityColors::automatic;
    if (const char* value = option("ravenemu_gbc_dmg_colors"))
        for (std::size_t index = 0; index < values.size(); ++index)
            if (values[index] == value) colors = static_cast<ravenemu::GbcCompatibilityColors>(index);
    machine.set_gbc_compatibility_colors(colors);
}
#endif
void apply_options(ravenemu::Core& machine) {
    read_live_options();
#if defined(RAVENEMU_LIBRETRO_GBA)
    using ravenemu::GbaSaveType;
    struct SaveChoice { std::string_view value; GbaSaveType type; };
    constexpr std::array<SaveChoice, 6> save_choices{{
        {"sram", GbaSaveType::sram}, {"flash64", GbaSaveType::flash_64k},
        {"flash128", GbaSaveType::flash_128k}, {"eeprom512", GbaSaveType::eeprom_512},
        {"eeprom8k", GbaSaveType::eeprom_8k}, {"none", GbaSaveType::none},
    }};
    std::optional<GbaSaveType> save_type;
    if (const char* value = option("ravenemu_gba_save_type"))
        for (const auto& choice : save_choices) if (choice.value == value) save_type = choice.type;
    machine.set_gba_forced_save_type(save_type);
    std::optional<bool> rtc;
    if (option_is("ravenemu_gba_rtc", "enabled")) rtc = true;
    else if (option_is("ravenemu_gba_rtc", "disabled")) rtc = false;
    machine.set_gba_forced_rtc(rtc);
    apply_solar_option(machine);
#else
    apply_dmg_colors(machine);
#endif
}
// The image options, the sensors and the solar light change at any time during the game.
void update_options() {
    bool updated = false;
    if (!core || !env_cb || !env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) || !updated) return;
    read_live_options();
    update_device_sensors();
    for (auto& player : players) {
#if defined(RAVENEMU_LIBRETRO_GBA)
        apply_solar_option(*player.core);
#else
        apply_dmg_colors(*player.core);
#endif
    }
}

} // namespace ravenemu::libretro
