#pragma once

#include "services/service.hpp"

// « news:u » et « news:s », les annonces du menu HOME, que personne ne lira.
namespace ravenemu::n3ds {

class NewsService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
