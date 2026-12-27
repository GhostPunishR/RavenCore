#pragma once

#include "rsp/vector_state.hpp"

#include <cstdint>

// Une instruction du RSP décodée d'avance. Le même programme passe des milliers
// de fois : chercher sa fonction une fois par écriture de l'IMEM, et non à
// chaque passage, évite l'essentiel du décodage.
namespace ravenemu::n64 {

class ScalarUnit;

// Exécute une instruction. Reçoit l'adresse de l'instruction qui suit, et rend
// celle d'après : la suivante, ou la cible d'un saut.
using ScalarHandler = std::uint32_t (*)(ScalarUnit& unit, std::uint32_t code, std::uint32_t following) noexcept;

struct ProgramStep {
    VectorHandler vector = nullptr; // calcul vectoriel : ni saut, ni registre scalaire
    ScalarHandler scalar = nullptr; // tout le reste
    std::uint32_t code = 0;
};

} // namespace ravenemu::n64
