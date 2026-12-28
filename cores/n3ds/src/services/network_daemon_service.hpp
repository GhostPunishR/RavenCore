#pragma once

#include "services/service.hpp"

// « ndm:u » : tâches de fond du réseau, que le programme suspend pendant qu'il
// joue. Il n'y en a pas : les suspendre réussit toujours.
namespace ravenemu::n3ds {

class NetworkDaemonService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
