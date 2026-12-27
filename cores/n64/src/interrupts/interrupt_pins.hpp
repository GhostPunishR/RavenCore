#pragma once

#include <cstdint>

// Les huit demandes d'interruption du VR4300, rangées comme le champ IP du
// registre Cause : IP0 et IP1 sont écrites par le programme, IP2 vient du RCP
// (interface MI), IP3 du port de la cartouche, où se branche le 64DD, IP7 du
// compteur Compare. IP4 (bouton Reset) ne sert pas encore.
namespace ravenemu::n64 {

struct InterruptPins {
    static constexpr std::uint8_t software = 0x03;
    static constexpr std::uint8_t rcp = 0x04;
    static constexpr std::uint8_t cartridge = 0x08;
    static constexpr std::uint8_t timer = 0x80;

    std::uint8_t pending = 0;

    void set(std::uint8_t pin, bool active) noexcept {
        pending = static_cast<std::uint8_t>(active ? pending | pin : pending & ~pin);
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(pending); }
};

} // namespace ravenemu::n64
