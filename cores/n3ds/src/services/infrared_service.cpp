#include "services/infrared_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void InfraredService::handle(Request& request) {
    constexpr auto nobody =
        result::make(result::Level::status, result::Summary::status_changed, result::Module::ir, result::timed_out);
    switch (request.command()) {
    case 0x1:  // Initialize
    case 0x2:  // Shutdown
    case 0x4:  // WaitSendTransfer
        return request.reply(result::success);
    case 0x3:  // StartSendTransfer
        request.kernel().signal(*sent_);
        return request.reply(result::success);
    case 0x5:  // StartRecvTransfer
        request.kernel().signal(*received_);
        return request.reply(result::success);
    case 0x6:  // WaitRecvTransfer
        request.reply(nobody, 2);
        return request.set(2, 0);
    case 0x9:  // SetBitRate
        bit_rate_ = request.word(1);
        return request.reply(result::success);
    case 0xa:  // GetBitRate
        request.reply(result::success, 2);
        return request.set(2, bit_rate_);
    case 0xb:  // SetIRLEDState
        lamp_ = request.word(1);
        return request.reply(result::success);
    case 0xc: return request.reply_zeros(1);  // GetIRLEDRecvState
    case 0xd:                                 // GetSendFinishedEvent
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {sent_});
    case 0xe:                                 // GetRecvFinishedEvent
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {received_});
    default: return request.unsupported("ir:u");
    }
}

} // namespace ravenemu::n3ds
