#pragma once

#include "services/service.hpp"

// « frd:u », la liste d'amis. La console n'est pas inscrite au service : elle
// n'a ni ami, ni compte en ligne, et ne s'y connecte jamais.
namespace ravenemu::n3ds {

class FriendsService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
