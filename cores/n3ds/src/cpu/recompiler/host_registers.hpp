#pragma once

#include "cpu/recompiler/arm64_assembler.hpp"

// Rôle des registres de l'hôte dans le code recompilé. R0 à R14 du programme
// occupent W0 à W14 en permanence, et ses drapeaux ceux de l'hôte : une
// instruction ARM devient le plus souvent une seule instruction ARM64. Le code
// n'appelle aucune fonction ; W18, réservé par Android et macOS, n'est pas touché.
namespace ravenemu::n3ds::recompiler::host {

inline constexpr Host link = 14;  // R14 du programme
// Libres pendant une instruction. `target` porte aussi l'adresse d'un saut calculé.
inline constexpr Host target = 15;
inline constexpr Host scratch = 16;
inline constexpr Host scratch2 = 17;
inline constexpr Host value = 24;
inline constexpr Host flags = 25;
inline constexpr Host carry = 26;
// Fixes d'un bloc à l'autre.
inline constexpr Host state = 19;      // registres du programme en mémoire (Layout)
inline constexpr Host reads = 20;      // table des pages lisibles
inline constexpr Host writes = 21;     // table des pages inscriptibles
inline constexpr Host remaining = 22;  // instructions que la tranche peut encore exécuter
inline constexpr Host blocks = 23;     // table des blocs connus (BlockEntry)

} // namespace ravenemu::n3ds::recompiler::host
