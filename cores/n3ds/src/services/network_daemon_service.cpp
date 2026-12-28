#include "services/network_daemon_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void NetworkDaemonService::handle(Request& request) {
    switch (request.command()) {
    case 0x1:   // EnterExclusiveState
    case 0x2:   // LeaveExclusiveState
    case 0x4:   // LockState
    case 0x5:   // UnlockState
    case 0x6:   // SuspendDaemons
    case 0x7:   // ResumeDaemons
    case 0x8:   // SuspendScheduler
    case 0x9:   // ResumeScheduler
    case 0x14:  // OverrideDefaultDaemons
    case 0x15:  // ResetDefaultDaemons
        return request.reply(result::success);
    default: return request.unsupported("ndm:u");
    }
}

} // namespace ravenemu::n3ds
