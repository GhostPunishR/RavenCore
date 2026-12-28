#include "services/secure_connection_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr auto offline = result::nothing_there(result::Module::ssl);
constexpr auto unknown_number = result::make(result::Level::permanent, result::Summary::invalid_argument, result::Module::ssl,
                                             result::invalid_handle_value);

} // namespace

void SecureConnectionService::handle(Request& request) {
    switch (request.command()) {
    case 0x01:                                             // Initialize
    case 0x10: return request.reply(result::success);      // SeedRNG
    case 0x02: return connections_.answer(request, result::Module::ssl);           // CreateContext
    case 0x0d:                                             // OpenClientCertContext
    case 0x0e: return certificates_.answer(request, result::Module::ssl);          // OpenDefaultClientCertContext
    case 0x0f:                                             // CloseClientCertContext
        return request.reply(certificates_.give_back(request.word(1)) ? result::success : unknown_number);
    case 0x11:  // GenerateRandomData
        random_.fill(request, request.lent_buffer(2));
        return request.reply(result::success, 1, 2);
    case 0x12:  // InitializeConnectionSession
    case 0x1f:  // ContextInitSharedmem
    case 0x20:  // AddCert
        return request.reply(connections_.contains(request.word(1)) ? result::success : unknown_number);
    case 0x13:  // StartConnection
    case 0x1c:  // ContextGetProtocolCipher
    case 0x1d:  // ContextGetState
        return request.reply(connections_.contains(request.word(1)) ? offline : unknown_number);
    case 0x14:  // StartConnectionGetOut
        request.reply(connections_.contains(request.word(1)) ? offline : unknown_number, 3);
        request.set(2, 0);
        return request.set(3, 0);
    case 0x1e:  // DestroyContext
        return request.reply(connections_.give_back(request.word(1)) ? result::success : unknown_number);
    default: return request.unsupported("ssl");
    }
}

} // namespace ravenemu::n3ds
