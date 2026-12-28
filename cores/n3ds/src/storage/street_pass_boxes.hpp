#pragma once

#include "storage/file_tree.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// Boîtes de StreetPass, que la console garde pour les jeux : une par jeu, avec ses
// messages reçus et ceux à donner. Noms et formats d'après 3dbrew (« CECD Services »,
// « StreetPass »). La console tient à jour la liste des boîtes, la description de
// chacune et l'index des messages à donner.
namespace ravenemu::n3ds {

class StreetPassBoxes {
public:
    // Ce que les programmes désignent, par les numéros de la console.
    enum class Item : std::uint32_t {
        list = 1,
        box = 2,
        received_box = 3,
        sent_box = 4,
        sent_index = 5,
        received_message = 6,
        sent_message = 7,
        root_folder = 10,
        box_folder = 11,
        received_folder = 12,
        sent_folder = 13,
        first_attachment = 101,  // icône, titre…
        last_attachment = 199,
    };
    enum class Status { done, not_found, full, invalid };
    using MessageId = std::array<std::uint8_t, 8>;

    explicit StreetPassBoxes(FileTree& files) noexcept : files_(files) {}

    [[nodiscard]] static constexpr bool is_folder(Item item) noexcept { return item >= Item::root_folder && item <= Item::sent_folder; }
    // Vrai pour ce qui s'ouvre par son seul numéro, sans identifiant de message.
    [[nodiscard]] static constexpr bool is_openable(Item item) noexcept {
        return (item >= Item::list && item <= Item::sent_index) || is_folder(item) ||
               (item >= Item::first_attachment && item <= Item::last_attachment);
    }

    // Fichier ou dossier, nul s'il n'existe pas.
    [[nodiscard]] std::shared_ptr<const FileNode> find(std::uint32_t title, Item item);
    Status create_folder(std::uint32_t title, Item item);
    // Remplace tout le fichier, et crée les dossiers qui le portent.
    Status write(std::uint32_t title, Item item, std::span<const std::uint8_t> bytes);
    // Un dossier part avec ce qu'il contient.
    Status remove(std::uint32_t title, Item item);

    [[nodiscard]] std::shared_ptr<const FileNode> message(std::uint32_t title, bool sent, const MessageId& id) const;
    // Range un message dans une boîte déjà décrite. Un identifiant nul en reçoit un neuf.
    Status add_message(std::uint32_t title, bool sent, MessageId& id, std::span<const std::uint8_t> bytes);
    Status remove_message(std::uint32_t title, bool sent, const MessageId& id);

    // Sceau d'un message : HMAC-SHA-256 de son contenu, juste après lui. Faux si le
    // message n'a pas la place du sien, ou ne porte pas celui de cette clé.
    [[nodiscard]] static bool seal(std::span<std::uint8_t> message, std::span<const std::uint8_t> key);
    [[nodiscard]] static bool sealed_with(std::span<const std::uint8_t> message, std::span<const std::uint8_t> key);

private:
    [[nodiscard]] static FilePath path(std::uint32_t title, Item item);
    [[nodiscard]] static FilePath message_path(std::uint32_t title, bool sent, const MessageId& id);
    Status write(const FilePath& path, std::span<const std::uint8_t> bytes);
    Status create_folders(const FilePath& path);
    [[nodiscard]] MessageId free_id(std::uint32_t title, bool sent) const;
    // Remet la description d'une boîte d'accord avec un message ajouté (son en-tête) ou ôté.
    Status describe(std::uint32_t title, bool sent, const MessageId& id, std::span<const std::uint8_t> header);
    // Ajoute ou ôte de la liste la boîte de ce jeu, selon qu'elle existe.
    Status list_box(std::uint32_t title);

    FileTree& files_;
};

} // namespace ravenemu::n3ds
