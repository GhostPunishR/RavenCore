#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

// Codes Action Replay de la DS (GBATEK, « DS Cart Cheat Action Replay DS ») et
// de la 3DS, dont le format en descend, écrits pour RavenCore. L'appareil relit
// sa liste de codes pendant le jeu : RavenCore les exécute une fois par image,
// sur la mémoire que leur donne la console.
//
// Ce que GBATEK ne dit pas, RavenCore le choisit :
// - chaque code s'exécute avec ses propres registres (offset, datareg,
//   conditions, boucle), remis à zéro à chaque image ; seul le compteur du
//   code C5 passe d'une image à la suivante ;
// - un IF sauté parce qu'une condition englobante est fausse compte quand
//   même comme un niveau, que son ENDIF referme ;
// - le code C4, qui donne l'adresse de la liste dans la mémoire de
//   l'appareil, est refusé : cette liste n'est pas dans la console.
//
// Les codes 3DS (Gateway, GateShark, Rosalina) suivent la liste de types que
// publie CTRPluginFramework. Ils diffèrent de ceux de la DS sur quatre points :
// - une condition lit toujours à l'adresse du code plus l'offset ;
// - C0 fait exécuter la boucle Y fois, et non Y + 1 ;
// - DD exécute la suite quand tous les boutons de Y sont tenus ;
// - C4, C5, C6 et F n'existent pas.
// Les types que CTRPluginFramework ajoute (seconds registres, calculs, tirages au
// hasard, programmes ARM) sont refusés : deux codes publics sur mille s'en servent.
namespace ravenemu {

// Un code refusé ; le message dit pourquoi.
class ActionReplayError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Mémoire vue par les codes : lectures et écritures de 1, 2 ou 4 octets. À la
// console de dire ce que donne une adresse non alignée, ou hors de sa mémoire.
class ActionReplayMemory {
public:
    virtual ~ActionReplayMemory() = default;
    [[nodiscard]] virtual std::uint32_t read(std::uint32_t address, unsigned width) = 0;
    virtual void write(std::uint32_t address, std::uint32_t value, unsigned width) = 0;
};

// La console dont vient un code.
enum class ActionReplayFormat : std::uint8_t { ds, n3ds };

// Un code : ses lignes de deux mots, telles qu'entrées, et le compteur du code
// C5, qui passe d'une exécution à l'autre.
struct ActionReplayCode {
    std::vector<std::array<std::uint32_t, 2>> lines;
    std::uint32_t counter{};
    ActionReplayFormat format{};
};

inline constexpr std::size_t action_replay_max_lines = 4096;

// Lignes « XXXXXXXX YYYYYYYY » (ou « XXXXXXXXYYYYYYYY »), séparées par des
// espaces, des retours à la ligne, '+', ',' ou ';'. L'identifiant du jeu qui
// ouvre une liste DS (« ABCD-NNNNNNNN ») est ignoré. Lève ActionReplayError pour
// un code mal écrit, un type inconnu de cette console, ou des octets manquants
// après un code E.
[[nodiscard]] ActionReplayCode parse_action_replay(std::string_view text, ActionReplayFormat format = ActionReplayFormat::ds);

// Une exécution du code. `steps` : les étapes permises (une par ligne
// exécutée, une par mot ou octet copié), diminuées de celles faites ; à zéro,
// le code s'arrête là où il en est. `buttons` : les boutons tenus, comme les
// nomme le code DD de la 3DS.
void run_action_replay(ActionReplayCode& code, ActionReplayMemory& memory, std::uint32_t& steps, std::uint32_t buttons = 0);

// Les codes du frontend, rangés par numéro : un code désactivé ou refusé
// laisse sa place vide, pour que les suivants restent où le frontend les a mis.
class ActionReplayList {
public:
    static constexpr unsigned max_codes = 1024;
    // Étapes permises à chaque code, à chaque image : de quoi remplir 4 Mio, mot
    // par mot. Un code qui boucle sans fin s'arrête là, sans retenir les autres.
    static constexpr std::uint32_t steps_per_code = 1U << 20U;

    explicit ActionReplayList(ActionReplayFormat format = ActionReplayFormat::ds) noexcept : format_(format) {}

    void clear() noexcept { codes_.clear(); }
    // Lève ActionReplayError pour un numéro hors limite ou un code refusé ; sa
    // place reste alors vide.
    void set(unsigned index, bool enabled, std::string_view text);
    [[nodiscard]] bool empty() const noexcept;
    // Une exécution de chaque code, dans l'ordre.
    void run_on(ActionReplayMemory& memory, std::uint32_t buttons = 0);

private:
    ActionReplayFormat format_;
    std::vector<std::optional<ActionReplayCode>> codes_;
};

} // namespace ravenemu
