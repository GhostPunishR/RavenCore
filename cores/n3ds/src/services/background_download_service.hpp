#pragma once

#include "services/service.hpp"

// « boss:U » et « boss:P », les téléchargements de fond (SpotPass). Les tâches
// sont acceptées ; sans réseau, aucune ne rapporte rien.
namespace ravenemu::n3ds {

class BackgroundDownloadService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
