#pragma once

#include "services/service.hpp"

// « ptm:u » : batterie, couvercle et podomètre. La console est ouverte, chargée
// et sur secteur.
namespace ravenemu::n3ds {

class PowerService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
