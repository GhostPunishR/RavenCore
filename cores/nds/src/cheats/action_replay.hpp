#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

// Codes Action Replay DS (GBATEK, « DS Cart Cheat Action Replay DS »), écrits
// pour RavenCore. L'appareil s'accroche au programme de l'ARM7 et relit sa
// liste de codes pendant le jeu : RavenCore exécute les codes une fois par
// image, au début du V-Blank, sur la mémoire que voit l'ARM7 (RAM principale
// et WRAM ; ni la VRAM, ni les TCM, ni les E/S).
//
// Ce que GBATEK ne dit pas, RavenCore le choisit :
// - chaque code s'exécute avec ses propres registres (offset, datareg,
//   conditions, boucle), remis à zéro à chaque image ; seul le compteur du
//   code C5 passe d'une image à la suivante ;
// - un IF sauté parce qu'une condition englobante est fausse compte quand
//   même comme un niveau, que son ENDIF referme ;
// - une adresse de mot ou de demi-mot non alignée est arrondie en dessous,
//   comme le fait STR ;
// - le code C4, qui donne l'adresse de la liste dans la mémoire de
//   l'appareil, est refusé : cette liste n'est pas dans la console.
namespace ravenemu::nds {

class Machine;

// Un code refusé ; le message dit pourquoi.
class ActionReplayError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Mémoire vue par les codes : lectures et écritures de 1, 2 ou 4 octets, à une
// adresse alignée sur leur taille.
class CheatMemory {
public:
    virtual ~CheatMemory() = default;
    [[nodiscard]] virtual std::uint32_t read(std::uint32_t address, unsigned width) = 0;
    virtual void write(std::uint32_t address, std::uint32_t value, unsigned width) = 0;
};

// Un code : ses lignes de deux mots, telles qu'entrées, et le compteur du code
// C5, qui passe d'une exécution à l'autre.
struct ActionReplayCode {
    std::vector<std::array<std::uint32_t, 2>> lines;
    std::uint32_t counter{};
};

inline constexpr std::size_t action_replay_max_lines = 4096;

// Lignes « XXXXXXXX YYYYYYYY » (ou « XXXXXXXXYYYYYYYY »), séparées par des
// espaces, des retours à la ligne, '+', ',' ou ';'. L'identifiant du jeu qui
// ouvre une liste (« ABCD-NNNNNNNN ») est ignoré. Lève ActionReplayError pour
// un code mal écrit, un type inconnu, le code C4, ou des octets manquants
// après un code E.
[[nodiscard]] ActionReplayCode parse_action_replay(std::string_view text);

// Une exécution du code. `steps` : les étapes permises (une par ligne
// exécutée, une par mot ou octet copié), diminuées de celles faites ; à zéro,
// le code s'arrête là où il en est.
void run_action_replay(ActionReplayCode& code, CheatMemory& memory, std::uint32_t& steps);

// Les codes du frontend, rangés par numéro : un code désactivé ou refusé
// laisse sa place vide, pour que les suivants restent où le frontend les a mis.
class ActionReplay {
public:
    static constexpr unsigned max_codes = 1024;
    // Étapes permises à chaque code, à chaque image : de quoi remplir les
    // 4 Mio de la RAM principale, mot par mot. Un code qui boucle sans fin
    // s'arrête là, sans retenir les autres.
    static constexpr std::uint32_t steps_per_code = 1U << 20U;

    void clear() noexcept { codes_.clear(); }
    // Lève ActionReplayError pour un numéro hors limite ou un code refusé ; sa
    // place reste alors vide.
    void set(unsigned index, bool enabled, std::string_view text);
    [[nodiscard]] bool empty() const noexcept;
    // Une fois par image, au début du V-Blank ; rien pendant la veille, où
    // l'ARM7 qui porte l'appareil est arrêté.
    void run(Machine& machine);

private:
    std::vector<std::optional<ActionReplayCode>> codes_;
};

} // namespace ravenemu::nds
