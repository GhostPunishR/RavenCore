#pragma once

#include "ravenemu/binary_io.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Fichiers et dossiers que le programme peut modifier, en mémoire : une sauvegarde
// ou la carte SD. L'hôte les garde d'une partie à l'autre.
namespace ravenemu::n3ds {

struct FileNode {
    static constexpr std::size_t maximum_name = 255;
    explicit FileNode(bool is_folder) noexcept : folder(is_folder) {}

    // Le nœud qu'un état fait naître n'est dans aucune arborescence : FileTree::restore
    // l'y remet.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(folder);
        archive.dynamic(bytes, std::numeric_limits<std::uint32_t>::max());
        archive.table(entries, std::numeric_limits<std::uint16_t>::max(), [&archive](std::u16string& name, std::shared_ptr<FileNode>& node) {
            archive.dynamic(name, maximum_name);
            archive.object(node);
        });
    }

    bool folder;
    bool removed{};  // encore ouvert par le programme, mais ôté de l'arborescence
    std::vector<std::uint8_t> bytes;                             // d'un fichier
    std::map<std::u16string, std::shared_ptr<FileNode>> entries;  // d'un dossier
};

using FilePath = std::vector<std::u16string>;  // vide : la racine

class FileTree {
public:
    enum class Status { done, not_found, already_exists, wrong_kind, not_empty, full, bad_name };
    // Place offerte. Un fichier occupe des blocs entiers ; un dossier, aucun.
    struct Limits {
        std::uint64_t bytes{};
        std::uint32_t entries{};
    };
    static constexpr std::uint32_t block_size = 0x200;
    static constexpr unsigned maximum_depth = 128;
    static constexpr std::size_t maximum_name = FileNode::maximum_name;

    explicit FileTree(Limits limits) : limits_(limits) {}

    // Un nom que l'hôte pourrait aussi donner à un vrai fichier : ni séparateur, ni « .. ».
    [[nodiscard]] static bool valid_name(std::u16string_view name) noexcept;

    [[nodiscard]] std::shared_ptr<FileNode> find(const FilePath& path) const;
    [[nodiscard]] Status create_file(const FilePath& path, std::uint64_t size);
    [[nodiscard]] Status create_folder(const FilePath& path);
    [[nodiscard]] Status remove(const FilePath& path, bool folder, bool with_content = false);
    [[nodiscard]] Status move(const FilePath& from, const FilePath& to, bool folder);

    [[nodiscard]] Status resize(FileNode& file, std::uint64_t size);
    // Place à remplir dans un fichier, agrandi au besoin ; absente si elle ne tient pas.
    [[nodiscard]] std::optional<std::span<std::uint8_t>> writable(FileNode& file, std::uint64_t offset, std::uint32_t size);

    [[nodiscard]] const Limits& limits() const noexcept { return limits_; }
    [[nodiscard]] std::uint64_t free_bytes() const noexcept { return limits_.bytes - used_bytes_; }
    // Change à chaque modification : l'hôte sait quand garder les fichiers.
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }

    void save(detail::BinaryWriter& writer) const;
    // Lève SaveStateError si les octets sont abîmés.
    void load(detail::BinaryReader& reader);

    // Dans un état instantané, les fichiers sont des objets : le programme en tient d'ouverts.
    template <class Archive>
    void serialize(Archive& archive) {
        archive(limits_.bytes, limits_.entries);
        archive.object(root_);
    }
    // Une fois tous les fichiers relus, reprend les siens et recompte leur place. Faux
    // s'ils ne forment pas une arborescence.
    [[nodiscard]] bool restore();

private:
    struct Place {
        FileNode* folder{};
        std::shared_ptr<FileNode> node;  // nul si le nom est libre
    };
    [[nodiscard]] Place place(const FilePath& path) const;
    [[nodiscard]] Status insert(const FilePath& path, bool folder, std::uint64_t size);
    void release(FileNode& node);
    [[nodiscard]] bool adopt(FileNode& node, unsigned level);

    Limits limits_;
    std::shared_ptr<FileNode> root_ = std::make_shared<FileNode>(true);
    std::uint64_t used_bytes_{};
    std::uint32_t used_entries_{};
    std::uint64_t revision_{};
};

} // namespace ravenemu::n3ds
