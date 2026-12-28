#pragma once

#include "kernel/object.hpp"

#include <memory>
#include <utility>

// Service du système, pris par l'hôte. Le programme lui parle par messages.
namespace ravenemu::n3ds {

class Request;

class Service {
public:
    Service() = default;
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;
    virtual ~Service() = default;

    // Répond au message que le fil en cours a posé dans sa mémoire locale.
    virtual void handle(Request& request) = 0;
};

// Lien ouvert par le programme vers un service.
class Session final : public WaitObject {
public:
    explicit Session(std::shared_ptr<Service> target) noexcept : service(std::move(target)) {}
    [[nodiscard]] bool ready(const Thread& thread) const noexcept override {
        static_cast<void>(thread);
        return false;
    }
    template <class Archive>
    void serialize(Archive& archive) { archive.object(service); }

    std::shared_ptr<Service> service;
};

} // namespace ravenemu::n3ds
