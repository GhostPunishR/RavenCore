#pragma once

#include "kernel/clock.hpp"
#include "kernel/process_memory.hpp"

#include <cstdint>

// Les deux pages du système que tout programme peut lire : réglages du noyau
// (version, mémoire) et état de la console (heure, batterie, relief).
namespace ravenemu::n3ds {

// `local_time` : heure de la console au démarrage, en secondes depuis 1970.
void map_system_pages(ProcessMemory& memory, std::int64_t local_time);
// Remet la console à l'heure à l'instant `now` du noyau.
void set_time(ProcessMemory& memory, std::int64_t local_time, Ticks now);

} // namespace ravenemu::n3ds
