#include "services/security_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void SecurityService::handle(Request& request) {
    switch (request.command()) {
    case 0x0a: return request.reply_zeros(2);  // GetLocalFriendCodeSeed : aucun code ami
    case 0x0b: return request.reply_zeros(1);  // GetDeviceId
    case 0x0d:                                 // GenerateRandomBytes
        random_.fill(request, request.lent_buffer(2));
        return request.reply(result::success, 1, 2);
    default: return request.unsupported("ps");
    }
}

} // namespace ravenemu::n3ds
