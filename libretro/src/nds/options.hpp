#pragma once

#include "machine/user_settings.hpp"
#include "nds/screens.hpp"

// Options de RavenNDS : la langue de la console, appliquée à chaque machine
// neuve (chargement du jeu, redémarrage), et la disposition des deux écrans,
// appliquée tout de suite.
namespace ravenemu::libretro::nds_options {

void declare();
// Réglages utilisateur du firmware d'après l'option de langue.
[[nodiscard]] ravenemu::nds::UserSettings user_settings();
[[nodiscard]] ScreenLayout screen_layout();
// Vrai si le frontend signale un changement d'option depuis la dernière fois.
[[nodiscard]] bool updated();

} // namespace ravenemu::libretro::nds_options
