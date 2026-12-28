#include "services/config_service.hpp"

#include "services/request.hpp"

#include <string_view>

namespace ravenemu::n3ds {

namespace {

// Pays où la langue se parle, dans la numérotation de la console.
std::uint8_t country(Language language, Region region) noexcept {
    if (region == Region::japan) return 1;
    if (region == Region::america) return 49;
    switch (language) {
    case Language::french: return 77;
    case Language::german: return 78;
    case Language::italian: return 83;
    case Language::dutch: return 94;
    case Language::portuguese: return 98;
    case Language::spanish: return 105;
    default: return 110;
    }
}

} // namespace

// Numéros et tailles d'après GBATEK, « 3DS Files - Configuration ».
std::vector<std::uint8_t> ConfigService::block(std::uint32_t id) const {
    switch (id) {
    case 0x0005'0005: return std::vector<std::uint8_t>(0x20);  // réglage du relief
    case 0x0007'0001: return {1};                              // stéréo
    case 0x0009'0001: return {'R', 'a', 'v', 'e', 'n', 'E', 'm', 'u'};
    case 0x000a'0000: {                                        // nom de l'utilisateur, en UTF-16
        std::vector<std::uint8_t> name(0x1c);
        constexpr std::string_view text = "Raven";
        for (std::size_t index = 0; index < text.size(); ++index) name[index * 2] = static_cast<std::uint8_t>(text[index]);
        return name;
    }
    case 0x000a'0001: return {1, 1};                           // anniversaire
    case 0x000a'0002: return {static_cast<std::uint8_t>(language_)};
    case 0x000b'0000: return {0, 0, 1, country(language_, region_)};
    case 0x000d'0000: return {0xff, 0xff, 0, 0};               // contrat accepté
    default: return {};
    }
}

void ConfigService::handle(Request& request) {
    constexpr auto unknown_block =
        result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::config, result::not_found_value);
    constexpr auto bad_size =
        result::make(result::Level::permanent, result::Summary::wrong_argument, result::Module::config, 0x3ec);
    switch (request.command()) {
    case 0x1: {  // GetConfigInfoBlk2
        const auto id = request.word(2);
        const auto content = block(id);
        if (content.empty()) {
            request.kernel().log("cfg:u : réglage inconnu, n° " + std::to_string(id));
            return request.reply(unknown_block);
        }
        if (request.word(1) != content.size()) return request.reply(bad_size);
        request.space().write_bytes(request.word(4), content);
        return request.reply(result::success, 1, 2);
    }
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
    default: return request.unsupported("cfg:u");
    }
}

} // namespace ravenemu::n3ds
