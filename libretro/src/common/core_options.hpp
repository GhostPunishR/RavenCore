#pragma once

#include <libretro.h>

#include <span>
#include <string_view>
#include <vector>

// Options d'un cœur, communes à RavenGBC, RavenGBA et RavenNDS : libellées en
// français et rangées par catégories pour un frontend qui connaît les options
// v2 ; un plus ancien reçoit la liste simple « Libellé; a|b|c ». Le premier
// choix est la valeur par défaut.
namespace ravenemu::libretro {

struct OptionChoice { const char* value; const char* label; };
struct OptionSpec {
    const char* key;
    const char* label;
    const char* info;
    const char* category;
    std::vector<OptionChoice> choices;
};

// `categories` finit par une catégorie nulle.
void declare_options(std::span<const OptionSpec> specs, std::span<const retro_core_option_v2_category> categories);
// Valeur choisie dans le frontend ; nulle s'il n'en donne pas.
const char* option(const char* key);
bool option_is(const char* key, std::string_view value);

} // namespace ravenemu::libretro
