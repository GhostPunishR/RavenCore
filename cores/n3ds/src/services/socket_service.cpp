#include "services/socket_service.hpp"

#include "services/request.hpp"

#include <array>
#include <cstdint>

namespace ravenemu::n3ds {

namespace {

// Erreurs des connexions, rendues négatives après le code de retour.
enum class SocketError : std::uint32_t {
    unknown_family = 5,
    unknown_socket = 8,
    host_unreachable = 23,
    invalid_value = 28,
    too_many = 33,
    network_down = 38,
    network_unreachable = 40,
    not_connected = 56,
};

constexpr std::uint32_t internet_family = 2;
constexpr std::uint32_t name_unknown = static_cast<std::uint32_t>(-305);  // réponse de getaddrinfo
constexpr std::uint32_t polled_size = 12;                                 // numéro, événements voulus et obtenus
constexpr std::uint32_t most_polled = 1024;

void answer(Request& request, std::uint32_t value, unsigned translated = 0) {
    request.reply(result::success, 2, translated);
    request.set(2, value);
}
void refuse(Request& request, SocketError error) { answer(request, 0U - static_cast<std::uint32_t>(error)); }

} // namespace

// Rien n'arrive : la liste revient sans événement.
void SocketService::answer_poll(Request& request) {
    const auto count = request.word(1);
    const auto given = request.copied_buffer(5);
    if (count > most_polled || given.size < count * polled_size) return refuse(request, SocketError::invalid_value);
    auto list = request.read(given.address, count * polled_size);
    for (std::size_t index = 0; index < list.size(); ++index)
        if (index % polled_size >= 8) list[index] = 0;
    request.write(request.reply_buffer(0), list);
    answer(request, 0);
}

void SocketService::handle(Request& request) {
    // Commandes dont le premier mot est le numéro d'une connexion.
    const auto on_socket = [&](std::optional<SocketError> error = std::nullopt) {
        if (!sockets_.contains(request.word(1))) return refuse(request, SocketError::unknown_socket);
        if (error) return refuse(request, *error);
        answer(request, 0);
    };
    switch (request.command()) {
    case 0x01: return request.reply(result::success);  // InitializeSockets
    case 0x19:                                         // ShutdownSockets
    case 0x21:                                         // CloseSockets
        sockets_.clear();
        return request.reply(result::success);
    case 0x23: return request.reply(result::success);  // AddGlobalSocket
    case 0x02: {                                       // Socket
        if (request.word(1) != internet_family) return refuse(request, SocketError::unknown_family);
        const auto number = sockets_.take();
        return number ? answer(request, *number) : refuse(request, SocketError::too_many);
    }
    case 0x0b:  // Close
        return sockets_.give_back(request.word(1)) ? answer(request, 0) : refuse(request, SocketError::unknown_socket);
    case 0x03:                       // Listen
    case 0x05:                       // Bind
    case 0x12:                       // SetSockOpt
    case 0x13:                       // Fcntl
    case 0x15: return on_socket();   // Sockatmark
    case 0x04:                       // Accept
    case 0x07:                       // RecvFrom
    case 0x08: return on_socket(SocketError::network_down);         // RecvFrom, petite réponse
    case 0x06:                                                      // Connect
    case 0x09:                                                      // SendTo
    case 0x0a: return on_socket(SocketError::network_unreachable);  // SendTo, petit message
    case 0x0c:                                                      // Shutdown
    case 0x18: return on_socket(SocketError::not_connected);        // GetPeerName
    case 0x0d:                                                      // GetHostByName
    case 0x0e: return refuse(request, SocketError::host_unreachable);  // GetHostByAddr
    case 0x0f:                                                         // GetAddrInfo
        request.reply(result::success, 3);
        request.set(2, name_unknown);
        return request.set(3, 0);
    case 0x10: return answer(request, name_unknown);  // GetNameInfo
    case 0x11:                                        // GetSockOpt
    case 0x1a: {                                      // GetNetworkOpt : ni adresse, ni voisin
        const auto on_network = request.command() == 0x1a;
        if (!on_network && !sockets_.contains(request.word(1))) return refuse(request, SocketError::unknown_socket);
        const auto length = request.word(on_network ? 3 : 4);
        request.clear(request.reply_buffer(0));
        request.reply(result::success, 3);
        request.set(2, 0);
        return request.set(3, length);
    }
    case 0x14: return answer_poll(request);  // Poll
    case 0x16: return answer(request, 0);    // GetHostId : pas d'adresse
    case 0x17: {                             // GetSockName : adresse nulle
        if (!sockets_.contains(request.word(1))) return refuse(request, SocketError::unknown_socket);
        constexpr std::array<std::uint8_t, 8> address{8, internet_family};
        request.write(request.reply_buffer(0), address);
        return answer(request, 0);
    }
    default: return request.unsupported("soc");
    }
}

} // namespace ravenemu::n3ds
