#pragma once

#include "services/random_source.hpp"
#include "services/service.hpp"

// « ps:ps ». Le programme y prend des octets au hasard. Ce qui demande les clés
// de la console est refusé : le cœur n'en a aucune.
namespace ravenemu::n3ds {

class SecurityService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(random_); }

private:
    RandomSource random_;
};

} // namespace ravenemu::n3ds
