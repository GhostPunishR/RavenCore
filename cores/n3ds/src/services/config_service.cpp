#include "services/config_service.hpp"

#include "services/country_codes.hpp"
#include "services/owner_profile.hpp"
#include "services/request.hpp"

#include <array>
#include <bit>
#include <cstdio>
#include <string_view>

namespace ravenemu::n3ds {

namespace {

constexpr auto unknown_setting =
    result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::config, result::not_found_value);

struct Country {
    std::uint8_t code;  // dans la numérotation de la console
    std::string_view name;
};

// Pays où la langue se parle.
Country country(Language language, Region region) noexcept {
    if (region == Region::japan) return {1, "Japan"};
    if (region == Region::america) return {49, "United States"};
    switch (language) {
    case Language::french: return {77, "France"};
    case Language::german: return {78, "Deutschland"};
    case Language::italian: return {83, "Italia"};
    case Language::dutch: return {94, "Nederland"};
    case Language::portuguese: return {98, "Portugal"};
    case Language::spanish: return {105, "Espa\xf1""a"};  // numéros des caractères, comme en UTF-16
    default: return {110, "United Kingdom"};
    }
}

// Le même nom pour chacune des seize langues que prévoit la console.
std::vector<std::uint8_t> country_names(std::string_view name) {
    constexpr std::size_t languages = 16, name_size = 0x80;
    std::vector<std::uint8_t> names(languages * name_size);
    for (std::size_t language = 0; language < languages; ++language)
        for (std::size_t index = 0; index < name.size(); ++index)
            names[language * name_size + index * 2] = static_cast<std::uint8_t>(name[index]);
    return names;
}

// Mesures qui servent au relief, en millimètres : écart des yeux, leur distance à l'écran,
// largeur et hauteur de celui-ci, puis quatre de sens inconnu. Toutes les consoles ont les
// mêmes (3dbrew, « Config Savegame ») ; un jeu divise par elles pour placer sa caméra.
std::vector<std::uint8_t> stereo_display() {
    constexpr std::array measures{62.0F, 289.0F, 76.8F, 46.08F, 10.0F, 5.0F, 55.58F, 21.57F};
    std::vector<std::uint8_t> bytes;
    for (const auto measure : measures)
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(std::bit_cast<std::uint32_t>(measure) >> shift));
    return bytes;
}

// Cinq régions du Royaume-Uni ont changé de numéro : 3 à 7 dans la première version,
// et le suivant dans la seconde, qui tourne en rond.
std::uint32_t translate_country(std::uint32_t info, bool to_second) noexcept {
    constexpr std::uint32_t united_kingdom = 110, first = 3, count = 5;
    const auto region = info >> 16U & 0xffU;
    if ((info & 0xff00'ffffU) != united_kingdom << 24U || region < first || region >= first + count) return info;
    const auto moved = first + (region - first + (to_second ? 1 : count - 1)) % count;
    return (info & 0xff00'ffffU) | moved << 16U;
}

} // namespace

// Numéros et tailles d'après GBATEK, « 3DS Files - Configuration ».
std::vector<std::uint8_t> ConfigService::block(std::uint32_t id) const {
    switch (id) {
    case 0x0003'0001: return std::vector<std::uint8_t>(8);     // écart entre l'heure affichée et l'horloge : aucun
    case 0x0005'0005: return stereo_display();                 // réglage du relief
    case 0x0007'0000: return std::vector<std::uint8_t>(0x214); // filtres du son en relief
    case 0x0007'0001: return {1};                              // stéréo
    case 0x0007'0002: return std::vector<std::uint8_t>(8);     // annulation de l'écho du microphone
    case 0x0009'0000:  // identifiant de la console, dont les deux derniers octets sont tirés au hasard
    case 0x0009'0001: return {'R', 'a', 'v', 'e', 'n', 'E', 'm', 'u'};
    case 0x0009'0002: return {'m', 'u', 0, 0};
    case 0x000a'0000: {                                        // nom de l'utilisateur
        const auto name = owner_name_utf16<0x1c>();
        return {name.begin(), name.end()};
    }
    case 0x000a'0001: return {1, 1};                           // anniversaire
    case 0x000a'0002: return {static_cast<std::uint8_t>(language_)};
    case 0x000b'0000: return {0, 0, 1, country(language_, region_).code};
    case 0x000b'0001: return country_names(country(language_, region_).name);
    case 0x000b'0002: return country_names({});                // province, non précisée
    case 0x000b'0003: return std::vector<std::uint8_t>(4);     // coordonnées
    case 0x000c'0000: return std::vector<std::uint8_t>(0xc0);  // aucune restriction parentale
    case 0x000c'0001: return std::vector<std::uint8_t>(0x14);
    case 0x000c'0002: return std::vector<std::uint8_t>(0x200);
    case 0x000d'0000: return {accepted_agreement[0], accepted_agreement[1], 0, 0};
    case 0x000e'0000: return {0};                              // aucun envoi automatique
    case 0x0016'0000: return std::vector<std::uint8_t>(4);     // sens inconnu
    case 0x0013'0000: return std::vector<std::uint8_t>(4);     // console du commerce
    default: return {};
    }
}

void ConfigService::read_block(Request& request) const {
    constexpr auto bad_size =
        result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::config, 0x3ec);
    const auto id = request.word(2);
    const auto content = block(id);
    if (content.empty()) {
        std::array<char, 48> text{};
        std::snprintf(text.data(), text.size(), "cfg : réglage 0x%08x inconnu", static_cast<unsigned>(id));
        request.kernel().log(text.data());
        return request.reply(unknown_setting);
    }
    if (request.word(1) != content.size()) return request.reply(bad_size);
    request.space().write_bytes(request.word(4), content);
    request.reply(result::success, 1, 2);
}

void ConfigService::handle(Request& request) {
    switch (request.command()) {
    case 0x001:  // GetConfigInfoBlk2, Blk4 et Blk8 : le même réglage, selon les droits du programme
    case 0x401:
    case 0x801: return read_block(request);
    case 0x2:  // SecureInfoGetRegion
        request.reply(result::success, 2);
        return request.set(2, static_cast<std::uint32_t>(region_));
    case 0x3:  // GenHashConsoleUnique : la même console pour tous
        request.reply(result::success, 3);
        request.set(2, 0x5261'7665U ^ request.word(1));
        return request.set(3, 0x6e33'4453U);
    case 0x4:  // GetRegionCanadaUSA
        request.reply(result::success, 2);
        return request.set(2, region_ == Region::america);
    case 0x5:  // GetSystemModel : 0, la première 3DS
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0x6:  // GetModelNintendo2DS : 0 pour une 2DS
        request.reply(result::success, 2);
        return request.set(2, 1);
    case 0x8:  // TranslateCountryInfo
        request.set(2, translate_country(request.word(1), (request.word(2) & 0xffU) != 0));
        return request.reply(result::success, 2);
    case 0x9: {  // GetCountryCodeString
        const auto code = country_code(request.word(1) & 0xffffU);
        request.reply(code ? result::success : unknown_setting, 2);
        return request.set(2, code ? static_cast<std::uint32_t>((*code)[0]) | static_cast<std::uint32_t>((*code)[1]) << 8U : 0U);
    }
    case 0xa: {  // GetCountryCodeID
        const std::array<char, 2> letters{static_cast<char>(request.word(1)), static_cast<char>(request.word(1) >> 8U)};
        const auto number = country_number({letters.data(), letters.size()});
        request.reply(result::success, 2);
        return request.set(2, number.value_or(0xff));
    }
    case 0xb: return request.reply_zeros(1);  // IsNFCSupported : pas sur la première console
    default: return request.unsupported("cfg");
    }
}

} // namespace ravenemu::n3ds
