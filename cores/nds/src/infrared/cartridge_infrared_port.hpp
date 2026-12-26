#pragma once

#include "cartridge/save_memory.hpp"

#include <cstdint>

// Puce infrarouge des cartouches dont le code de jeu commence par « I »
// (Pokémon HeartGold et SoulSilver, Noir et Blanc, Noir 2 et Blanc 2), d'après
// GBATEK (« DS Cart Infrared Cartridge SPI Commands ») : seule sur le SPI de la
// cartouche, elle garde derrière elle la puce de sauvegarde. Le premier octet
// après la sélection est sa commande :
// - 00h : les octets suivants passent à la puce de sauvegarde, relâchée avec
//   elle ;
// - 08h : sa version, AAh (celle de la série Pokémon) ;
// - 01h, réception : aucun paquet, longueur 0 ; 02h, émission : rien ne part.
//   Aucun appareil n'est en face (podomètre, autre console).
// Choix de RavenCore, faute de détail dans GBATEK : la puce rend 00h pendant
// l'octet de commande et hors des réponses ci-dessus ; sa mémoire (commandes
// 03h à 07h) n'est pas modélisée.
namespace ravenemu::nds {

class CartridgeInfraredPort {
public:
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(selected_, command_, version_sent_);
    }
    void reset() noexcept { *this = {}; }

    // Un octet sur le bus : rend l'octet de la puce, ou de la sauvegarde
    // derrière elle. `instruction` : celle qui l'écrit (save_memory.hpp).
    std::uint8_t transfer(std::uint8_t value, SaveMemory& save, std::uint32_t instruction) {
        if (!selected_) {
            selected_ = true;
            command_ = value;
            version_sent_ = false;
            return 0;
        }
        if (command_ == save_access) return save.transfer(value, instruction);
        if (command_ == read_version && !version_sent_) {
            version_sent_ = true;
            return version;
        }
        return 0;
    }
    // Fin de la commande (chip select relâché) : la sauvegarde est relâchée
    // avec la puce ; elle n'a rien à faire si elle n'a rien reçu.
    void deselect(SaveMemory& save) noexcept {
        save.deselect();
        selected_ = false;
    }

private:
    static constexpr std::uint8_t save_access = 0x00;
    static constexpr std::uint8_t read_version = 0x08;
    static constexpr std::uint8_t version = 0xaa;

    bool selected_{};
    std::uint8_t command_{};
    bool version_sent_{};
};

} // namespace ravenemu::nds
