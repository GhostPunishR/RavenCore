#pragma once

#include "kernel/synchronization.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>

// « ir:u », le port infrarouge : personne n'est en face. Les envois se perdent et
// les réceptions finissent sans rien.
namespace ravenemu::n3ds {

class InfraredService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(sent_);
        archive.object(received_);
        archive(bit_rate_, lamp_);
    }

private:
    std::shared_ptr<Event> sent_ = std::make_shared<Event>(Reset::one_shot);
    std::shared_ptr<Event> received_ = std::make_shared<Event>(Reset::one_shot);
    std::uint32_t bit_rate_{};
    std::uint32_t lamp_{};
};

} // namespace ravenemu::n3ds
