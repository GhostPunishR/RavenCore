#include "services/local_wireless_service.hpp"

#include "services/request.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace ravenemu::n3ds {

namespace {

constexpr auto nobody = result::nothing_there(result::Module::uds);
constexpr std::uint32_t largest_announcement = 0xc8;

// Écoute des parties voisines : l'en-tête de la liste, qui est vide.
void answer_scan(Request& request, unsigned buffer_index) {
    const std::array<std::uint32_t, 3> header{request.word(1), 12, 0};  // place offerte, octets écrits, parties
    std::array<std::uint8_t, sizeof(header)> bytes{};
    std::memcpy(bytes.data(), header.data(), bytes.size());
    request.write(request.lent_buffer(buffer_index), bytes);
    const auto event = request.completion_event();
    request.reply(result::success, 1, 2);
    if (event) request.kernel().signal(*event);
}

} // namespace

void LocalWirelessService::handle(Request& request) {
    switch (request.command()) {
    case 0x1b:  // InitializeWithVersion
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {status_changed_});
    case 0x12:  // Bind : l'événement annonce des données, qui n'arrivent pas
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {std::make_shared<Event>(Reset::one_shot)});
    case 0x03:  // Shutdown
        announcement_.clear();
        return request.reply(result::success);
    case 0x07:                                          // UpdateNetworkAttribute
    case 0x08:                                          // DestroyNetwork
    case 0x0a:                                          // DisconnectNetwork
    case 0x13:                                          // Unbind
    case 0x21: return request.reply(result::success);   // SetProbeResponseParam
    case 0x0b: return request.reply_zeros(12);          // GetConnectionStatus : aucune partie
    case 0x0f: return answer_scan(request, 19);         // RecvBeaconBroadcastData
    case 0x22: return answer_scan(request, 17);         // ScanOnConnection
    case 0x10: {                                        // SetApplicationData
        const auto given = request.copied_buffer(2);
        const auto size = std::min({request.word(1), given.size, largest_announcement});
        announcement_ = request.read(given.address, size);
        return request.reply(result::success);
    }
    case 0x11: {  // GetApplicationData
        const auto written = request.write(request.reply_buffer(0), announcement_);
        request.reply(result::success, 2, 2);
        return request.set(2, written);
    }
    case 0x14: return request.reply_zeros(2);   // PullPacket : aucun octet
    case 0x1a: return request.reply_zeros(1);   // GetChannel
    case 0x05:                                  // EjectClient
    case 0x06:                                  // EjectSpectator
    case 0x0d:                                  // GetNodeInformation
    case 0x17:                                  // SendTo
    case 0x1d:                                  // BeginHostingNetwork
    case 0x1e:                                  // ConnectToNetwork
    case 0x1f: return request.reply(nobody);    // DecryptBeaconData
    default: return request.unsupported("nwm::UDS");
    }
}

} // namespace ravenemu::n3ds
