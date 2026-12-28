#pragma once

#include "services/service.hpp"

// « ac:u » et « ac:i », la connexion à un point d'accès. Il n'y en a aucun : la
// console se dit hors ligne, et toute connexion finit aussitôt sans résultat.
namespace ravenemu::n3ds {

class ConnectionService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
