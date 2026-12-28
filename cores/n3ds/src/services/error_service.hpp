#pragma once

#include "services/service.hpp"

// « err:f » : le programme y annonce une erreur fatale, puis s'arrête.
namespace ravenemu::n3ds {

class ErrorService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
