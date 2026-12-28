#pragma once

#include "services/service.hpp"

#include <map>
#include <memory>
#include <string>

// « srv: », l'annuaire : le programme y demande un service par son nom.
namespace ravenemu::n3ds {

class ServiceManager final : public Service {
public:
    void add(std::string name, std::shared_ptr<Service> service) { services_[std::move(name)] = std::move(service); }
    void handle(Request& request) override;

private:
    std::map<std::string, std::shared_ptr<Service>> services_;
};

} // namespace ravenemu::n3ds
