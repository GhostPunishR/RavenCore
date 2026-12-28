#include "services/background_download_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void BackgroundDownloadService::handle(Request& request) {
    constexpr std::uint32_t task_failed = 7;
    switch (request.command()) {
    case 0x001:  // InitializeSession
    case 0x401:  // la même, pour un programme du système
    case 0x002:  // SetStorageInfo
    case 0x003:  // UnregisterStorage
    case 0x00b:  // RegisterTask
    case 0x00c:  // UnregisterTask
    case 0x014:  // SendProperty
    case 0x01d:  // StartTaskImmediate
    case 0x01e:  // CancelTask
    case 0x026:  // DeleteNsData
    case 0x033:  // StartBgImmediate
        return request.reply(result::success);
    case 0x020:  // GetTaskState
        request.reply_zeros(3);
        return request.set(2, task_failed);
    case 0x034: return request.reply_zeros(1);  // GetTaskProperty0
    case 0x027:                                 // GetNsDataHeaderInfo
    case 0x028:                                 // ReadNsData
        return request.reply(result::nothing_there(result::Module::boss));
    default: return request.unsupported("boss");
    }
}

} // namespace ravenemu::n3ds
