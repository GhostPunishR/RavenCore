#include "common/core_options.hpp"

#include "common/frontend.hpp"

#include <string>

namespace ravenemu::libretro {

void declare_options(std::span<const OptionSpec> specs, std::span<const retro_core_option_v2_category> categories) {
    unsigned version = 0;
    if (env_cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && version >= 2) {
        // Le frontend garde ces pointeurs : stockage statique.
        static std::vector<retro_core_option_v2_category> category_list;
        category_list.assign(categories.begin(), categories.end());
        static std::vector<retro_core_option_v2_definition> definitions;
        definitions.assign(specs.size() + 1, retro_core_option_v2_definition{});
        for (std::size_t index = 0; index < specs.size(); ++index) {
            const auto& spec = specs[index];
            auto& definition = definitions[index];
            definition.key = spec.key;
            definition.desc = spec.label;
            definition.info = spec.info;
            definition.category_key = spec.category;
            for (std::size_t choice = 0; choice < spec.choices.size(); ++choice)
                definition.values[choice] = {spec.choices[choice].value, spec.choices[choice].label};
            definition.default_value = spec.choices.front().value;
        }
        retro_core_options_v2 options{category_list.data(), definitions.data()};
        if (env_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &options)) return;
    }
    static std::vector<std::string> texts;
    static std::vector<retro_variable> variables;
    texts.clear();
    variables.clear();
    for (const auto& spec : specs) {
        std::string text = std::string(spec.label) + "; ";
        for (std::size_t choice = 0; choice < spec.choices.size(); ++choice)
            text += (choice ? "|" : "") + std::string(spec.choices[choice].value);
        texts.push_back(std::move(text));
    }
    for (std::size_t index = 0; index < specs.size(); ++index) variables.push_back({specs[index].key, texts[index].c_str()});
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

} // namespace ravenemu::libretro
