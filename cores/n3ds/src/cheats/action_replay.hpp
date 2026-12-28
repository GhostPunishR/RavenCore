#pragma once

#include "ravenemu/action_replay.hpp"

// Codes Action Replay 3DS (Gateway, GateShark, Rosalina), exécutés par la partie
// commune aux cœurs, une fois par image, sur la mémoire virtuelle du programme.
//
// Comme l'appareil, un code écrit aussi dans les pages que le programme ne peut
// que lire : la plupart des codes publics retouchent ses instructions. Une adresse
// n'a pas à être alignée. Là où le programme n'a pas de mémoire, une lecture rend 0
// et une écriture ne fait rien : un pointeur pas encore prêt n'arrête pas le jeu.
//
// Un état instantané garde ce que les codes ont écrit, et pas les codes.
namespace ravenemu::n3ds {

class Console;
struct Controls;

class ActionReplay : public ActionReplayList {
public:
    ActionReplay() noexcept : ActionReplayList(ActionReplayFormat::n3ds) {}
    // Une fois par image, avant elle. Les conditions de boutons lisent `controls`.
    void run(Console& console, const Controls& controls);
};

} // namespace ravenemu::n3ds
