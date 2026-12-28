#pragma once

#include "cartridge/program.hpp"
#include "common/screen_layout.hpp"
#include "services/config_service.hpp"

// Options de Raven3DS : la disposition des écrans, appliquée tout de suite ; la
// langue et la région de la console, la façon d'exécuter ses processeurs et son
// accessoire, au chargement du jeu et au redémarrage.
namespace ravenemu::libretro::n3ds_options {

void declare();
[[nodiscard]] ScreenLayout screen_layout();
[[nodiscard]] ravenemu::n3ds::Language language();
// Automatique : une région où le jeu se vendait, l'Europe s'il n'en dit rien.
[[nodiscard]] ravenemu::n3ds::Region region(const ravenemu::n3ds::Program& program);
// Faux pour interpréter les processeurs, même là où ils peuvent être recompilés.
[[nodiscard]] bool recompile();
// Vrai si le Circle Pad Pro est branché.
[[nodiscard]] bool circle_pad_pro();
// Vrai si le frontend signale un changement d'option depuis la dernière fois.
[[nodiscard]] bool updated();

} // namespace ravenemu::libretro::n3ds_options
