#pragma once

#include "services/service.hpp"

// « act:u », les comptes Nintendo Network. La console n'en a aucun.
namespace ravenemu::n3ds {

class AccountService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
