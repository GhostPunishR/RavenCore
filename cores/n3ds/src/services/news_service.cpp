#include "services/news_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void NewsService::handle(Request& request) {
    switch (request.command()) {
    case 0x1: return request.reply(result::success);  // AddNotification
    case 0x5: return request.reply_zeros(1);          // GetTotalNotifications
    case 0x7:                                         // SetNotificationHeader
    case 0x8:                                         // SetNotificationMessage
    case 0x9:                                         // SetNotificationImage
    case 0xb:                                         // GetNotificationHeader
    case 0xc:                                         // GetNotificationMessage
    case 0xd:                                         // GetNotificationImage
        return request.reply(result::nothing_there(result::Module::news));
    default: return request.unsupported("news");
    }
}

} // namespace ravenemu::n3ds
