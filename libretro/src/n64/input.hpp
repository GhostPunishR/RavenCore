#pragma once

#include "machine/machine.hpp"

#include <libretro.h>

#include <array>
#include <cstddef>

// Les quatre manettes de RavenN64 : qui est branché, ce que leurs boutons
// disent, et leur vibration.
namespace ravenemu::libretro {

class N64Controllers {
public:
    static constexpr std::size_t count = ravenemu::n64::PeripheralChip::port_count;

    // Décrit les commandes et les prises au frontend, et lui demande la vibration.
    // `voice` : un micro est branché, et ses mots se choisissent à la manette.
    void announce(bool voice);
    // Ce que le frontend branche dans une prise, avant ou pendant le jeu.
    void connect(std::size_t port, bool connected) noexcept;
    // Pose l'état des manettes dans la console. `without_pad` : la croix de la
    // première sert à autre chose.
    void read(ravenemu::n64::Machine& machine, bool without_pad) const;
    // Le bouton de l'appareil GameShark, sur la première manette.
    [[nodiscard]] bool gameshark_button() const;
    // Fait vibrer les manettes dont le moteur tourne.
    void rumble(const ravenemu::n64::Machine& machine);
    void stop_rumble();

private:
    void set_rumble(std::size_t port, bool active);

    std::array<bool, count> connected_{true, false, false, false};
    std::array<bool, count> rumbling_{};
    retro_set_rumble_state_t rumble_cb_ = nullptr;
};

} // namespace ravenemu::libretro
