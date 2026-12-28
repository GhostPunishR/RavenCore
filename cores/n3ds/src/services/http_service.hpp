#pragma once

#include "services/number_pool.hpp"
#include "services/service.hpp"

// « http:C », les pages d'internet. Le programme prépare ses demandes, qui
// échouent toutes : la console n'est reliée à aucun réseau.
namespace ravenemu::n3ds {

class HttpService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) { archive(contexts_, certificates_); }

private:
    NumberPool contexts_;
    NumberPool certificates_;  // chaînes, certificats qu'elles contiennent et certificats du client
};

} // namespace ravenemu::n3ds
