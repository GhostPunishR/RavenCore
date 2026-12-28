#pragma once

#include "services/service.hpp"

// « am:app », « am:net », « am:sys » et « am:u », les titres installés. La
// console n'a que le jeu en cours : ni contenu téléchargé, ni mise à jour.
namespace ravenemu::n3ds {

class TitleService final : public Service {
public:
    void handle(Request& request) override;
};

} // namespace ravenemu::n3ds
