#pragma once

#include "services/number_pool.hpp"
#include "services/service.hpp"

// « soc:U », les connexions directes à internet. Elles s'ouvrent et se règlent,
// mais aucune machine n'est joignable.
namespace ravenemu::n3ds {

class SocketService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(sockets_); }

private:
    void answer_poll(Request& request);

    NumberPool sockets_;
};

} // namespace ravenemu::n3ds
