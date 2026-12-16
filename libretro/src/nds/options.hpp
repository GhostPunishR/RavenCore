#pragma once

#include "machine/user_settings.hpp"
#include "nds/screens.hpp"

// Options de RavenNDS : la langue de la console, appliquée à chaque machine
// neuve (chargement du jeu, redémarrage), la disposition des deux écrans et le
// rendu 3D sur un fil, appliqués tout de suite.
namespace ravenemu::libretro::nds_options {

void declare();
// Réglages utilisateur du firmware d'après l'option de langue.
[[nodiscard]] ravenemu::nds::UserSettings user_settings();
[[nodiscard]] ScreenLayout screen_layout();
// Rendu 3D sur un fil à part (render_thread.hpp) : activé par défaut.
[[nodiscard]] bool render_thread();
// Vrai si le frontend signale un changement d'option depuis la dernière fois.
[[nodiscard]] bool updated();

} // namespace ravenemu::libretro::nds_options
