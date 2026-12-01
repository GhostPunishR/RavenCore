#pragma once

#include <cstdint>

// Fonctions de rappel des deux bus vers la machine, sans dépendre d'un bus.
namespace ravenemu::nds {

// Appel d'une SWI, renvoyé au BIOS pris par l'hôte.
struct SwiHook {
    bool (*call)(void* context, std::uint32_t comment, bool thumb){};
    void* context{};
};

// Adresse de l'instruction qui accède au bus, donnée par la machine : la
// cartouche s'en sert pour reconnaître la largeur d'adresse de sa puce de
// sauvegarde (save_memory.hpp).
struct InstructionHook {
    std::uint32_t (*address)(const void* cpu){};
    const void* cpu{};
    [[nodiscard]] std::uint32_t operator()() const { return address != nullptr ? address(cpu) : 0U; }
};

} // namespace ravenemu::nds
