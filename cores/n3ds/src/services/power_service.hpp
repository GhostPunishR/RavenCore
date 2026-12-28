#pragma once

#include "services/service.hpp"

// « ptm:u » et « ptm:sysm » : batterie, couvercle, podomètre et veille. La console
// est ouverte, chargée, sur secteur, et ne se met jamais en veille.
namespace ravenemu::n3ds {

class PowerService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
