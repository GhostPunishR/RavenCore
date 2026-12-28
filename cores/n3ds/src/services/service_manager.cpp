#include "services/service_manager.hpp"

#include "services/request.hpp"

namespace ravenemu::n3ds {

void ServiceManager::handle(Request& request) {
    constexpr auto service_not_available =
        result::make(result::Level::permanent, result::Summary::invalid_argument, result::Module::srv, 6);
    switch (request.command()) {
    case 0x1:  // RegisterClient
    case 0x9:  // Subscribe
    case 0xa:  // Unsubscribe
    case 0xc:  // PublishToSubscriber
        return request.reply(result::success);
    case 0x2:  // EnableNotification : un sémaphore, libéré à chaque annonce ; il n'y en a pas
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {std::make_shared<Semaphore>(0, 16)});
    case 0x5: {  // GetServiceHandle
        const auto name = request.name(1);
        const auto found = services_.find(name);
        if (found == services_.end()) {
            request.kernel().log("service absent : " + name);
            return request.reply(service_not_available);
        }
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {std::make_shared<Session>(found->second)});
    }
    case 0xb:  // ReceiveNotification
        request.reply(result::success, 2);
        return request.set(2, 0);
    case 0xe: {  // IsServiceRegistered
        const auto known = services_.contains(request.name(1));
        request.reply(result::success, 2);
        return request.set(2, known);
    }
    default: return request.unsupported("srv:");
    }
}

} // namespace ravenemu::n3ds
