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
    case 0xc: return answer(0);  // GetTotalStepCount
    default: return request.unsupported("ptm:u");
    }
}

} // namespace ravenemu::n3ds
