#pragma once

#include "cartridge/program.hpp"
#include "common/screen_layout.hpp"
#include "services/config_service.hpp"

// Options de Raven3DS : la disposition des écrans, appliquée tout de suite ; la
// langue et la région de la console, au chargement du jeu et au redémarrage.
namespace ravenemu::libretro::n3ds_options {

void declare();
[[nodiscard]] ScreenLayout screen_layout();
[[nodiscard]] ravenemu::n3ds::Language language();
// Automatique : une région où le jeu se vendait, l'Europe s'il n'en dit rien.
[[nodiscard]] ravenemu::n3ds::Region region(const ravenemu::n3ds::Program& program);
// Vrai si le frontend signale un changement d'option depuis la dernière fois.
[[nodiscard]] bool updated();

} // namespace ravenemu::libretro::n3ds_options
