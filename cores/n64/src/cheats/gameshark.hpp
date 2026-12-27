#pragma once

#include "memory/rdram.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string_view>
#include <vector>

// Codes GameShark et Action Replay de la Nintendo 64, écrits pour RavenCore
// d'après leur description publique (EnHacklopedia, « Hacking Nintendo 64 »).
// L'appareil s'accroche au gestionnaire d'exceptions du jeu et relit sa liste
// pendant la partie : RavenCore exécute les codes une fois par trame.
//
// Une ligne est « TTAAAAAA VVVV » : type, adresse dans la RDRAM, valeur.
// - 80, 81 (et A0, A1, sans passer par le cache) : écrire 8 ou 16 bits ;
// - 88, 89 : le même, tant que le bouton de l'appareil est appuyé ;
// - D0, D1 et D2, D3 : la ligne suivante seulement si 8 ou 16 bits sont égaux,
//   ou différents ; D8 à DB : et si le bouton est appuyé ;
// - 50 : répéter la ligne suivante (« 5000XXYY ZZZZ » : XX fois, l'adresse
//   avance de YY, la valeur de ZZZZ, avec son signe) ;
// - F0, F1, EE : écrire une seule fois, avant la première instruction du jeu.
//
// Ce que cette description ne dit pas, RavenCore le choisit : une condition
// fausse saute aussi les conditions qui la suivent, donc plusieurs conditions
// de suite doivent toutes être vraies. Les lignes qui règlent l'appareil lui-même
// (20, CC, DE, FF) n'ont rien à faire ici : elles sont acceptées sans effet.
namespace ravenemu::n64 {

// Un code refusé ; le message dit pourquoi.
class GameSharkError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct GameSharkLine {
    std::uint8_t type = 0;
    std::uint32_t address = 0; // sur 24 bits
    std::uint16_t value = 0;
};
using GameSharkCode = std::vector<GameSharkLine>;

inline constexpr std::size_t gameshark_max_lines = 4096;

// Des lignes « TTAAAAAA VVVV » ou « TTAAAAAAVVVV », séparées par des espaces, des
// retours à la ligne, '+', ',' ou ';'. Lève GameSharkError pour une ligne mal
// écrite, un type inconnu, ou un 50 sans écriture à répéter.
[[nodiscard]] GameSharkCode parse_gameshark(std::string_view text);

class GameShark {
public:
    void clear() noexcept { codes_.clear(); }
    // Remplace le code numéro `index`. Lève GameSharkError s'il est refusé ; la
    // place reste alors vide.
    void set(std::size_t index, bool enabled, std::string_view text);

    // Il y a de quoi faire avant la première instruction du jeu.
    [[nodiscard]] bool patches_boot() const noexcept;
    void patch_boot(Rdram& memory) const noexcept;
    // Une trame ; `button` : le bouton de l'appareil est appuyé.
    void run(Rdram& memory, bool button) const noexcept;

private:
    std::map<std::size_t, GameSharkCode> codes_;
};

} // namespace ravenemu::n64
