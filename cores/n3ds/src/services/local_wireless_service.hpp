#pragma once

#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <cstdint>
#include <memory>
#include <vector>

// « nwm::UDS », le jeu à plusieurs entre consoles voisines. Il s'ouvre, mais
// n'entend jamais personne et ne peut pas réunir de joueurs.
namespace ravenemu::n3ds {

class LocalWirelessService final : public Service {
public:
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(status_changed_);
        archive.dynamic(announcement_, largest_announcement);
    }

private:
    static constexpr std::uint32_t largest_announcement = 0xc8;

    // Changement d'état de la partie : ne vient jamais.
    std::shared_ptr<Event> status_changed_ = std::make_shared<Event>(Reset::one_shot);
    std::vector<std::uint8_t> announcement_;  // données que le programme veut joindre à sa partie
};

} // namespace ravenemu::n3ds
