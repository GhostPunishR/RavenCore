#include "nds/options.hpp"

#include "common/core_options.hpp"
#include "common/frontend.hpp"

#include <array>
#include <string_view>

namespace ravenemu::libretro::nds_options {

namespace {

// Langues du DS (réglages utilisateur, GBATEK « DS Firmware User Settings »).
enum : unsigned { japanese = 0, english = 1, french = 2, german = 3, italian = 4, spanish = 5 };

struct Language { std::string_view value; unsigned language; };
constexpr std::array<Language, 6> languages{{
    {"fr", french}, {"en", english}, {"de", german}, {"it", italian}, {"es", spanish}, {"ja", japanese},
}};

struct Layout { std::string_view value; ScreenLayout layout; };
constexpr std::array<Layout, 5> layouts{{
    {"top_bottom", ScreenLayout::top_bottom}, {"left_right", ScreenLayout::left_right},
    {"bottom_top", ScreenLayout::bottom_top}, {"top_only", ScreenLayout::top_only},
    {"bottom_only", ScreenLayout::bottom_only},
}};

// Langue du frontend, ramenée à celles du DS : l'anglais pour une autre ;
// le français, comme avant cette option, s'il n'en donne pas.
unsigned frontend_language() {
    unsigned language = RETRO_LANGUAGE_FRENCH;
    if (!env_cb || !env_cb(RETRO_ENVIRONMENT_GET_LANGUAGE, &language)) return french;
    switch (language) {
    case RETRO_LANGUAGE_JAPANESE: return japanese;
    case RETRO_LANGUAGE_FRENCH: return french;
    case RETRO_LANGUAGE_GERMAN: return german;
    case RETRO_LANGUAGE_ITALIAN: return italian;
    case RETRO_LANGUAGE_SPANISH: return spanish;
    default: return english;
    }
}

} // namespace

void declare() {
    static const std::array<OptionSpec, 3> specs{{
        {"ravenemu_nds_screen_layout", "Disposition des écrans",
         "Où placer les deux écrans dans l'image. Le crayon suit l'écran du bas où qu'il soit ; quand il n'est pas "
         "affiché, l'écran tactile ne répond pas.",
         "video",
         {{"top_bottom", "Haut, puis bas"}, {"left_right", "Côte à côte"}, {"bottom_top", "Bas, puis haut"},
          {"top_only", "Écran du haut seul"}, {"bottom_only", "Écran du bas seul"}}},
        {"ravenemu_nds_language", "Langue de la console",
         "Langue des réglages de la console, que suivent les jeux en plusieurs langues. Appliquée au chargement du "
         "jeu et au redémarrage. Automatique : celle du frontend, l'anglais si le DS ne la connaît pas, le français "
         "si le frontend ne la donne pas.",
         "system",
         {{"auto", "Automatique"}, {"fr", "Français"}, {"en", "Anglais"}, {"de", "Allemand"}, {"it", "Italien"},
          {"es", "Espagnol"}, {"ja", "Japonais"}}},
        {"ravenemu_nds_render_thread", "Image sur d'autres fils",
         "Trace la 3D et les lignes 2D sur deux autres cœurs du processeur pendant que la console avance : plus "
         "rapide, et la même image. Désactivé : tout sur un seul fil. Appliqué en jeu.",
         "video",
         {{"enabled", "Activé"}, {"disabled", "Désactivé"}}},
    }};
    static const std::array<retro_core_option_v2_category, 3> categories{{
        {"video", "Image", "Disposition des deux écrans et rendu 3D."},
        {"system", "Système", "Réglages de la console, appliqués au chargement du jeu et au redémarrage."},
        {nullptr, nullptr, nullptr},
    }};
    declare_options(specs, categories);
}

ravenemu::nds::UserSettings user_settings() {
    ravenemu::nds::UserSettings settings;
    settings.language = frontend_language();
    if (const char* value = option("ravenemu_nds_language"))
        for (const auto& choice : languages)
            if (choice.value == value) settings.language = choice.language;
    return settings;
}

ScreenLayout screen_layout() {
    if (const char* value = option("ravenemu_nds_screen_layout"))
        for (const auto& choice : layouts)
            if (choice.value == value) return choice.layout;
    return ScreenLayout::top_bottom;
}

bool render_thread() { return !option_is("ravenemu_nds_render_thread", "disabled"); }

bool updated() {
    bool changed = false;
    return env_cb && env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &changed) && changed;
}

} // namespace ravenemu::libretro::nds_options
