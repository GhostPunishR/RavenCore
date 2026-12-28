#include "services/connection_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t configuration_size = 0x200;

// Réglage d'une demande de connexion : rendu tel que le programme l'a donné.
void return_configuration(Request& request, unsigned index) {
    auto given = request.copied_buffer(index);
    const auto place = request.reply_buffer(0);
    if (given.size > configuration_size) given.size = configuration_size;
    if (given.address != place.address) request.write(place, request.read(given.address, given.size));
    request.reply(result::success, 1, 2);
}

} // namespace

void ConnectionService::handle(Request& request) {
    switch (request.command()) {
    case 0x01:  // CreateDefaultConfig
        request.clear(request.reply_buffer(0));
        return request.reply(result::success, 1, 2);
    case 0x04: return request.finish_at_once();  // ConnectAsync
    case 0x0a:                                   // GetLastErrorCode
    case 0x0b: return request.reply_zeros(1);    // GetLastDetailErrorCode
    case 0x0c:                                   // GetStatus : 1, pas de connexion
        request.reply(result::success, 2);
        return request.set(2, 1);
    case 0x0d: return request.reply_zeros(1);         // GetWifiStatus : aucun point d'accès
    case 0x22:                                        // SetAllowApType
    case 0x25: return return_configuration(request, 2);  // SetNetworkArea
    case 0x2d: return return_configuration(request, 3);  // SetRequestEulaVersion
    case 0x33:                                        // GetSecurityMode
    case 0x34:                                        // GetSSID
    case 0x35:                                        // GetSSIDLength
    case 0x36:                                        // GetProxyEnable
    case 0x39:                                        // GetProxyHost
        return request.reply(result::nothing_there(result::Module::ac));
    default: return request.unsupported("ac");
    }
}

} // namespace ravenemu::n3ds
