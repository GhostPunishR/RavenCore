#include "n3ds/options.hpp"

#include "common/core_options.hpp"
#include "common/frontend.hpp"

#include <array>
#include <string_view>

namespace ravenemu::libretro::n3ds_options {

namespace {

using ravenemu::n3ds::Language;
using ravenemu::n3ds::Region;

constexpr const char* layout_key = "ravenemu_n3ds_screen_layout";
constexpr const char* language_key = "ravenemu_n3ds_language";
constexpr const char* region_key = "ravenemu_n3ds_region";
constexpr const char* processor_key = "ravenemu_n3ds_processor";
constexpr const char* circle_pad_key = "ravenemu_n3ds_circle_pad_pro";

struct LanguageChoice {
    const char* value;
    const char* label;
    Language language;
};
constexpr std::array<LanguageChoice, 8> languages{{
    {"fr", "Français", Language::french},
    {"en", "Anglais", Language::english},
    {"de", "Allemand", Language::german},
    {"it", "Italien", Language::italian},
    {"es", "Espagnol", Language::spanish},
    {"nl", "Néerlandais", Language::dutch},
    {"pt", "Portugais", Language::portuguese},
    {"ja", "Japonais", Language::japanese},
}};

struct RegionChoice {
    const char* value;
    const char* label;
    Region region;
};
// Dans l'ordre où l'automatique les essaie.
constexpr std::array<RegionChoice, 3> regions{{
    {"europe", "Europe", Region::europe},
    {"america", "Amérique", Region::america},
    {"japan", "Japon", Region::japan},
}};

// Langue du frontend, ramenée à celles de la console : l'anglais pour une autre,
// le français s'il n'en donne pas.
Language frontend_language() {
    unsigned language = RETRO_LANGUAGE_FRENCH;
    if (!env_cb || !env_cb(RETRO_ENVIRONMENT_GET_LANGUAGE, &language)) return Language::french;
    switch (language) {
    case RETRO_LANGUAGE_JAPANESE: return Language::japanese;
    case RETRO_LANGUAGE_FRENCH: return Language::french;
    case RETRO_LANGUAGE_GERMAN: return Language::german;
    case RETRO_LANGUAGE_ITALIAN: return Language::italian;
    case RETRO_LANGUAGE_SPANISH: return Language::spanish;
    case RETRO_LANGUAGE_DUTCH: return Language::dutch;
    case RETRO_LANGUAGE_PORTUGUESE_BRAZIL:
    case RETRO_LANGUAGE_PORTUGUESE_PORTUGAL: return Language::portuguese;
    default: return Language::english;
    }
}

template <class Choices>
std::vector<OptionChoice> with_automatic(const Choices& choices) {
    std::vector<OptionChoice> result{{"auto", "Automatique"}};
    for (const auto& choice : choices) result.push_back({choice.value, choice.label});
    return result;
}

} // namespace

void declare() {
    static const std::array<OptionSpec, 5> specs{{
        {layout_key, "Disposition des écrans",
         "Où placer les deux écrans dans l'image. Le stylet suit l'écran du bas où qu'il soit ; quand il n'est pas "
         "affiché, l'écran tactile ne répond pas.",
         "video", screen_layout_choices()},
        {language_key, "Langue de la console",
         "Langue des réglages de la console, que suivent les jeux en plusieurs langues. Appliquée au chargement du jeu "
         "et au redémarrage. Automatique : celle du frontend, l'anglais si la console ne la connaît pas.",
         "system", with_automatic(languages)},
        {region_key, "Région de la console",
         "Appliquée au chargement du jeu et au redémarrage. Automatique : une région où le jeu se vendait.", "system",
         with_automatic(regions)},
        {processor_key, "Processeurs de la console",
         "Recompilés : traduits en code de l'appareil, bien plus vite, sur les appareils ARM 64 bits ; les autres "
         "interprètent toujours. Le jeu se déroule de la même façon dans les deux cas : interprétés sert à chercher "
         "l'origine d'un défaut. Appliqué au chargement du jeu et au redémarrage.",
         "system", {{"recompiled", "Recompilés"}, {"interpreted", "Interprétés"}}},
        {circle_pad_key, "Circle Pad Pro",
         "L'accessoire qui ajoute un second stick (le stick droit de la manette), ZL et ZR (L2 et R2). Seuls les jeux "
         "prévus pour lui s'en servent, souvent après un réglage dans leurs menus. Appliqué au chargement du jeu et au "
         "redémarrage.",
         "system", {{"connected", "Branché"}, {"absent", "Absent"}}},
    }};
    static const std::array<retro_core_option_v2_category, 3> categories{{
        {"video", "Image", "Disposition des deux écrans."},
        {"system", "Système", "Réglages de la console, appliqués au chargement du jeu et au redémarrage."},
        {nullptr, nullptr, nullptr},
    }};
    declare_options(specs, categories);
}

ScreenLayout screen_layout() { return chosen_screen_layout(layout_key); }

Language language() {
    if (const char* value = option(language_key))
        for (const auto& choice : languages)
            if (std::string_view{choice.value} == value) return choice.language;
    return frontend_language();
}

Region region(const ravenemu::n3ds::Program& program) {
    if (const char* value = option(region_key))
        for (const auto& choice : regions)
            if (std::string_view{choice.value} == value) return choice.region;
    // GBATEK, « 3DS Files - Video Icons (SMDH) » : un bit par région, au numéro de celle-ci.
    constexpr std::uint64_t allowed_regions = 0x2018;
    if (program.icon.size() < allowed_regions + 4) return Region::europe;
    const auto allowed = ravenemu::n3ds::little_endian<std::uint32_t>(program.icon.bytes(allowed_regions, 4), 0);
    for (const auto& choice : regions)
        if ((allowed >> static_cast<unsigned>(choice.region) & 1U) != 0) return choice.region;
    return Region::europe;
}

bool recompile() {
    const char* value = option(processor_key);
    return value == nullptr || std::string_view{value} != "interpreted";
}

bool circle_pad_pro() {
    const char* value = option(circle_pad_key);
    return value == nullptr || std::string_view{value} != "absent";
}

bool updated() {
    bool changed = false;
    return env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &changed) && changed;
}

} // namespace ravenemu::libretro::n3ds_options
