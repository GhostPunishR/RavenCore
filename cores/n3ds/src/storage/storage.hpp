#pragma once

#include "storage/file_tree.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

// Ce que la console garde pour le programme : sa sauvegarde, ses données
// supplémentaires (« extdata ») et la carte SD.
namespace ravenemu::n3ds {

// Sauvegarde ou données supplémentaires, telles que le programme les a préparées.
struct SaveArea {
    struct Format {
        std::uint32_t folders{};
        std::uint32_t files{};
        bool duplicated{};  // écrite en double, contre les coupures
    };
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
    static constexpr std::size_t maximum_extra_areas = 16;
    static constexpr std::size_t maximum_secure_values = 64;
    static constexpr std::size_t maximum_icon = 0x36c0;

    [[nodiscard]] static SaveArea make_area(const SaveArea::Format& format, std::uint64_t bytes);

    std::unique_ptr<SaveArea> save;                  // nulle tant que le programme ne l'a pas préparée
    std::map<std::uint64_t, SaveArea> extra;         // par identifiant
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint64_t> secure_values;  // contre le retour en arrière
    std::shared_ptr<FileTree> card = std::make_shared<FileTree>(card_limits);

    // La sauvegarde et les données supplémentaires, sans la carte SD.
    [[nodiscard]] std::vector<std::uint8_t> save_bytes() const;
    // Faux, sans rien changer, si les octets sont abîmés.
    [[nodiscard]] bool load_save(std::span<const std::uint8_t> bytes);
};

} // namespace ravenemu::n3ds
