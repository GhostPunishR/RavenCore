#pragma once

#include "storage/file_tree.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Ce que la console garde pour le programme : sa sauvegarde, ses données
// supplémentaires (« extdata »), ses boîtes de StreetPass et la carte SD.
namespace ravenemu::n3ds {

// Sauvegarde ou données supplémentaires, telles que le programme les a préparées.
struct SaveArea {
    struct Format {
        std::uint32_t folders{};
        std::uint32_t files{};
        bool duplicated{};  // écrite en double, contre les coupures
    };
    static constexpr std::size_t maximum_icon = 0x36c0;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(format.folders, format.files, format.duplicated);
        archive.object(tree);
        archive.dynamic(icon, maximum_icon);
    }

    Format format;
    std::shared_ptr<FileTree> tree;  // les programmes l'ouvrent : elle vit aussi longtemps qu'eux
    std::vector<std::uint8_t> icon;  // titre et icône des données supplémentaires
};

class Storage {
public:
    // Bornes de la mémoire de l'hôte. Les plus grandes sauvegardes en cartouche
    // n'en demandent qu'une petite partie.
    static constexpr FileTree::Limits area_limits{32ULL << 20U, 0x8000};
    static constexpr FileTree::Limits card_limits{128ULL << 20U, 0x1'0000};
    static constexpr FileTree::Limits street_pass_limits{2ULL << 20U, 0x1000};
    static constexpr std::size_t maximum_extra_areas = 16;
    static constexpr std::size_t maximum_secure_values = 64;
    static constexpr std::size_t maximum_icon = SaveArea::maximum_icon;

    using SecureSlot = std::pair<std::uint32_t, std::uint32_t>;  // emplacement, jeu

    [[nodiscard]] static SaveArea make_area(const SaveArea::Format& format, std::uint64_t bytes);

    // Nulle tant que le programme ne l'a pas préparée.
    [[nodiscard]] const SaveArea* save() const noexcept { return save_.get(); }
    void set_save(SaveArea area);

    // Données supplémentaires, par identifiant.
    [[nodiscard]] const std::map<std::uint64_t, SaveArea>& extra_areas() const noexcept { return extra_; }
    [[nodiscard]] const SaveArea* extra(std::uint64_t id) const noexcept;
    // Faux si elles existent déjà, ou s'il y en a trop.
    bool add_extra(std::uint64_t id, SaveArea area);
    bool remove_extra(std::uint64_t id);

    // Valeurs que le programme compare à sa sauvegarde, contre le retour en arrière.
    [[nodiscard]] std::optional<std::uint64_t> secure_value(const SecureSlot& slot) const;
    // Faux s'il y en a trop.
    bool set_secure_value(const SecureSlot& slot, std::uint64_t value);

    // Boîtes de StreetPass, que StreetPassBoxes range.
    [[nodiscard]] FileTree& street_pass() noexcept { return *street_pass_; }

    [[nodiscard]] FileTree& card() noexcept { return *card_; }
    [[nodiscard]] const std::shared_ptr<FileTree>& shared_card() const noexcept { return card_; }

    // Tout, sauf la carte SD.
    [[nodiscard]] std::vector<std::uint8_t> save_bytes() const;
    // Faux, sans rien changer, si les octets sont abîmés.
    [[nodiscard]] bool load_save(std::span<const std::uint8_t> bytes);
    // Augmente à chaque changement de ce que save_bytes() rend.
    [[nodiscard]] std::uint64_t save_revision() const noexcept;

    // Un état instantané, lui, prend aussi la carte SD.
    template <class Archive>
    void serialize(Archive& archive) {
        auto formatted = save_ != nullptr;
        archive(formatted);
        if constexpr (Archive::loading) save_ = formatted ? std::make_unique<SaveArea>() : nullptr;
        if (formatted) archive(*save_);
        archive.table(extra_, maximum_extra_areas, [&archive](std::uint64_t& id, SaveArea& area) { archive(id, area); });
        archive.table(secure_values_, maximum_secure_values, [&archive](SecureSlot& slot, std::uint64_t& value) {
            archive(slot.first, slot.second, value);
        });
        archive.object(street_pass_);
        archive.object(card_);
    }

private:
    // Compte un changement, et ceux d'un contenu qui disparaît.
    void count_change(const SaveArea* replaced) noexcept;

    std::unique_ptr<SaveArea> save_;
    std::map<std::uint64_t, SaveArea> extra_;
    std::map<SecureSlot, std::uint64_t> secure_values_;
    std::shared_ptr<FileTree> street_pass_ = std::make_shared<FileTree>(street_pass_limits);
    std::shared_ptr<FileTree> card_ = std::make_shared<FileTree>(card_limits);
    std::uint64_t changes_{};
};

} // namespace ravenemu::n3ds
