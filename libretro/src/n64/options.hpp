#pragma once

#include "machine/machine.hpp"

#include <cstddef>

// Options de RavenN64 : l'accessoire de chaque manette et le micro, appliqués tout de suite ;
// la puce de sauvegarde et l'Expansion Pak, au chargement du jeu.
namespace ravenemu::libretro::n64_options {

void declare();
[[nodiscard]] ravenemu::n64::Accessory accessory(std::size_t port, bool has_game_pak);
enum class VoiceUnit { automatic, present, absent };
[[nodiscard]] VoiceUnit voice_unit();
[[nodiscard]] ravenemu::n64::SaveType save_type();
[[nodiscard]] bool expansion_pak();
// Vrai si le frontend signale un changement d'option depuis la dernière fois.
[[nodiscard]] bool updated();

} // namespace ravenemu::libretro::n64_options
