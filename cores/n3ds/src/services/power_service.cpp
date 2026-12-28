#include "services/power_service.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void PowerService::handle(Request& request) {
    const auto answer = [&request](std::uint32_t value) {
        request.reply(result::success, 2);
        request.set(2, value);
    };
    switch (request.command()) {
    case 0x5: return answer(1);  // GetAdapterState : branchée
    case 0x6: return answer(1);  // GetShellState : ouverte
    case 0x7: return answer(5);  // GetBatteryLevel : pleine
    case 0x8: return answer(0);  // GetBatteryChargeState : pas en charge
    case 0x9: return answer(0);  // GetPedometerState : arrêté
    case 0xb:                    // GetStepHistory : aucun pas
        request.clear(request.lent_buffer(4));
        return request.reply(result::success, 1, 2);
    case 0xc: return answer(0);  // GetTotalStepCount
    case 0x402:                  // ReplyToSleepQuery
    case 0x403:                  // NotifySleepPreparationComplete
    case 0x404:                  // SetWakeEvents
    case 0x406:                  // RequestSleep
    case 0x408:                  // Awaken
    case 0x818:                  // ConfigureNew3DSCPU : sans effet sur la première console
        return request.reply(result::success);
    case 0x405: return request.reply_zeros(4);  // GetWakeReason
    case 0x407:                                 // ShutdownAsync
    case 0x409:                                 // RebootAsync
        request.kernel().log("ptm : le programme demande d'éteindre ou de relancer la console");
        request.kernel().finish();
        return request.reply(result::success);
    case 0x40a: return answer(0);  // CheckNew3DS : c'est la première console
    default: return request.unsupported("ptm");
    }
}

} // namespace ravenemu::n3ds
