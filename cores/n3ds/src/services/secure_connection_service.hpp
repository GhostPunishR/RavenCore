#pragma once

#include "services/number_pool.hpp"
#include "services/random_source.hpp"
#include "services/service.hpp"

// « ssl:C », les connexions chiffrées. Aucune n'aboutit, faute de réseau ; le
// programme y prend aussi des octets au hasard.
namespace ravenemu::n3ds {

class SecureConnectionService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(connections_, certificates_, random_); }

private:
    NumberPool connections_;
    NumberPool certificates_;
    RandomSource random_;
};

} // namespace ravenemu::n3ds
