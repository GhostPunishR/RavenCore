#pragma once

#include "services/request.hpp"
#include "storage/file_tree.hpp"

#include <cstdint>
#include <optional>
#include <vector>

// Chemin donné par le programme : un genre, une taille et l'adresse de son texte.
namespace ravenemu::n3ds {

class PathArgument {
public:
    enum class Kind : std::uint32_t { empty = 1, binary = 2, ascii = 3, utf16 = 4 };

    // Mots du message qui portent le genre, puis la taille, et l'adresse.
    PathArgument(const Request& request, unsigned kind, unsigned address);

    // Chemin texte depuis la racine ; absent, avec le code de `error`, s'il est mal formé.
    [[nodiscard]] std::optional<FilePath> path() const;
    [[nodiscard]] Result error() const noexcept;
    // Mot d'un chemin binaire de trois mots ; absent s'il est d'un autre genre.
    [[nodiscard]] std::optional<std::uint32_t> word(unsigned index) const;

private:
    static constexpr std::uint32_t maximum_size = 0x400;

    Kind kind_;
    bool too_long_{};
    std::vector<std::uint8_t> bytes_;
};

} // namespace ravenemu::n3ds
