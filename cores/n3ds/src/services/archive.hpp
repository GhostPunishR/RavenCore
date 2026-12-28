#pragma once

#include "storage/file_tree.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <utility>

// Archives ouvertes par le programme : un lieu où chercher des fichiers.
namespace ravenemu::n3ds {

enum class ArchiveId : std::uint32_t {
    program = 3,        // fichiers du programme lancé
    save = 4,           // sa sauvegarde
    extra = 6,          // données supplémentaires (« extdata »)
    card = 9,           // carte SD
};

struct OpenArchive {
    ArchiveId id{};
    std::shared_ptr<FileTree> tree;  // nulle pour les fichiers du programme
    std::uint32_t priority{};
};

class ArchiveTable {
public:
    static constexpr std::size_t capacity = 256;

    // Numéro donné au programme ; 0 si trop d'archives sont ouvertes.
    [[nodiscard]] std::uint64_t open(OpenArchive archive) {
        if (archives_.size() == capacity) return 0;
        archives_.emplace(++last_, std::move(archive));
        return last_;
    }
    [[nodiscard]] OpenArchive* find(std::uint64_t number) {
        const auto found = archives_.find(number);
        return found == archives_.end() ? nullptr : &found->second;
    }
    [[nodiscard]] bool close(std::uint64_t number) { return archives_.erase(number) != 0; }

private:
    std::map<std::uint64_t, OpenArchive> archives_;
    std::uint64_t last_{};
};

} // namespace ravenemu::n3ds
