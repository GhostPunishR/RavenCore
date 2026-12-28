#pragma once

#include "ravenemu/action_replay.hpp"

// Codes Action Replay DS, exécutés par la partie commune aux cœurs. L'appareil
// s'accroche au programme de l'ARM7 : ses codes s'exécutent au début du V-Blank,
// sur la mémoire que voit l'ARM7 (RAM principale et WRAM ; ni la VRAM, ni les
// TCM, ni les E/S). Une adresse de mot ou de demi-mot non alignée est arrondie en
// dessous, comme le fait STR.
namespace ravenemu::nds {

class Machine;

class ActionReplay : public ActionReplayList {
public:
    // Une fois par image, au début du V-Blank ; rien pendant la veille, où
    // l'ARM7 qui porte l'appareil est arrêté.
    void run(Machine& machine);
};

} // namespace ravenemu::nds
