#include "services/backlight_service.hpp"

#include "services/request.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

void BacklightService::handle(Request& request) {
    switch (request.command()) {
    case 0x0b:  // SetBrightness
        brightness_ = std::clamp(request.word(2), 1U, brightest);
        return request.reply(result::success);
    case 0x0a:                                          // SetBrightnessRaw
    case 0x0f:                                          // PowerOnAllBacklights
    case 0x10:                                          // PowerOffAllBacklights
    case 0x11:                                          // PowerOnBacklight
    case 0x12:                                          // PowerOffBacklight
    case 0x13: return request.reply(result::success);   // SetLedForceOff
    case 0x14: return request.reply_zeros(1);           // GetVendors
    case 0x15:                                          // GetBrightness
        request.reply(result::success, 2);
        return request.set(2, brightness_);
    default: return request.unsupported("gsp::Lcd");
    }
}

} // namespace ravenemu::n3ds
