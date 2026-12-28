#include "services/http_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

namespace {

constexpr auto offline = result::nothing_there(result::Module::http);
constexpr auto unknown_number = result::make(result::Level::permanent, result::Summary::invalid_argument, result::Module::http,
                                             result::invalid_handle_value);

} // namespace

void HttpService::handle(Request& request) {
    const auto close = [&request](NumberPool& pool) {
        request.reply(pool.give_back(request.word(1)) ? result::success : unknown_number);
    };
    switch (request.command()) {
    case 0x01: return request.reply(result::success);  // Initialize
    case 0x39:                                         // Finalize
        contexts_.clear();
        certificates_.clear();
        return request.reply(result::success);
    case 0x02: return contexts_.answer(request, result::Module::http);  // CreateContext
    case 0x03: return close(contexts_);        // CloseContext
    case 0x2d:                                 // CreateRootCertChain
    case 0x32:                                 // OpenClientCertContext
    case 0x33:                                 // OpenDefaultClientCertContext
        return certificates_.answer(request, result::Module::http);
    case 0x2e:                                       // DestroyRootCertChain
    case 0x34: return close(certificates_);          // CloseClientCertContext
    case 0x2f:                                       // RootCertChainAddCert
    case 0x30:                                       // RootCertChainAddDefaultCert
        if (!certificates_.contains(request.word(1))) return request.reply(unknown_number);
        return certificates_.answer(request, result::Module::http);
    case 0x31:  // RootCertChainRemoveCert
        return request.reply(certificates_.give_back(request.word(2)) ? result::success : unknown_number);
    case 0x04:  // CancelConnection
    case 0x08:  // InitializeConnectionSession
    case 0x0e:  // SetProxyDefault
    case 0x11:  // AddRequestHeader
    case 0x12:  // AddPostDataAscii
    case 0x13:  // AddPostDataBinary
    case 0x14:  // AddPostDataRaw
    case 0x24:  // AddTrustedRootCA
    case 0x25:  // AddDefaultCert
    case 0x26:  // SelectRootCertChain
    case 0x27:  // SetClientCert
    case 0x28:  // SetClientCertDefault
    case 0x29:  // SetClientCertContext
    case 0x2b:  // SetSSLOpt
    case 0x2c:  // SetSSLClearOpt
    case 0x37:  // SetKeepAlive
        return request.reply(contexts_.contains(request.word(1)) ? result::success : unknown_number);
    case 0x05:  // GetRequestState
    case 0x06:  // GetDownloadSizeState
    case 0x09:  // BeginRequest
    case 0x0b:  // ReceiveData
    case 0x0c:  // ReceiveDataTimeout
    case 0x1e:  // GetResponseHeader
    case 0x22:  // GetResponseStatusCode
    case 0x23:  // GetResponseStatusCodeTimeout
        return request.reply(contexts_.contains(request.word(1)) ? offline : unknown_number);
    default: return request.unsupported("http");
    }
}

} // namespace ravenemu::n3ds
