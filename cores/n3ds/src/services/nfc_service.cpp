#include "services/nfc_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void NfcService::handle(Request& request) {
    switch (request.command()) {
    case 0x01:  // Initialize
    case 0x02:  // Shutdown
    case 0x06:  // StopTagScanning
        state_ = State::stopped;
        return request.reply(result::success);
    case 0x05:  // StartTagScanning
    case 0x1f:  // StartOtherTagScanning
        state_ = State::searching;
        return request.reply(result::success);
    case 0x03:  // StartCommunication
    case 0x04:  // StopCommunication
    case 0x08:  // ResetTagScanState : seulement une figurine lue
    case 0x21:
    case 0x22: return request.reply(result::success);
    case 0x0d:  // GetTagState
        request.reply(result::success, 2);
        return request.set(2, static_cast<std::uint32_t>(state_));
    case 0x0f:  // CommunicationGetStatus : 2, le lecteur répond
        request.reply(result::success, 2);
        return request.set(2, 2);
    case 0x12: return request.reply_zeros(1);  // CommunicationGetResult
    case 0x07:                                 // LoadAmiiboData
    case 0x09:                                 // UpdateStoredAmiiboData
    case 0x11:                                 // GetTagInfo
    case 0x13:                                 // OpenAppData
    case 0x14:                                 // InitializeWriteAppData
    case 0x15:                                 // ReadAppData
    case 0x16:                                 // WriteAppData
    case 0x17:                                 // GetAmiiboSettings
    case 0x18:                                 // GetAmiiboConfig
    case 0x19:                                 // GetAppDataInitStruct
    case 0x20:                                 // SendTagCommand
        return request.reply(result::nothing_there(result::Module::nfc));
    default: return request.unsupported("nfc");
    }
}

} // namespace ravenemu::n3ds
