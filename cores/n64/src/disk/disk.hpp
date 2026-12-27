#pragma once

#include "disk/disk_geometry.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Un disque 64DD. Son image range les données bloc par bloc, sans les secteurs
// de correction. Deux ordres circulent : par numéros de blocs, le plus courant,
// ou piste par piste ; l'image est remise dans le premier.
namespace ravenemu::n64 {

enum class DiskRegion : std::uint8_t { japan, america, development };

class Disk {
public:
    static constexpr std::size_t identity_size = 32;

    // Lève RomLoadError si ce n'est pas l'image d'un disque 64DD.
    explicit Disk(std::vector<std::uint8_t> image);

    [[nodiscard]] const DiskGeometry& geometry() const noexcept { return geometry_; }
    [[nodiscard]] unsigned type() const noexcept;
    [[nodiscard]] DiskRegion region() const noexcept { return region_; }
    // Le mot qui la désigne sur le disque.
    [[nodiscard]] std::uint32_t region_code() const noexcept;
    // Code du jeu, version, numéro du disque, fabrication.
    [[nodiscard]] std::span<const std::uint8_t, identity_size> identity() const noexcept;
    // Ce que le lecteur charge au démarrage : des blocs entiers, à cette adresse.
    [[nodiscard]] std::uint32_t load_address() const noexcept;
    [[nodiscard]] std::size_t load_count() const noexcept;

    [[nodiscard]] std::span<const std::uint8_t> block(std::size_t number) const noexcept;
    // Les disques de développement ont de plus petits secteurs au début.
    [[nodiscard]] std::size_t sector_size(std::size_t block) const noexcept;
    // Certains blocs de la description sont faits pour ne pas se lire : les jeux
    // reconnaissent ainsi un vrai disque.
    [[nodiscard]] bool readable(std::size_t block) const noexcept;
    [[nodiscard]] std::span<const std::uint8_t> sector(std::size_t block, std::size_t index) const noexcept;
    void write_sector(std::size_t block, std::size_t index, std::span<const std::uint8_t> data) noexcept;

    // La partie que les jeux écrivent, à garder d'une partie à l'autre : les
    // blocs à la suite, comme les fichiers « .ram » des autres émulateurs.
    [[nodiscard]] std::span<std::uint8_t> writable_area() noexcept;
    struct Change {
        std::size_t offset = 0, length = 0; // dans writable_area()
    };
    // Ce que le jeu y a écrit depuis le dernier appel.
    [[nodiscard]] std::optional<Change> take_change() noexcept;

    // SHA-256 de la description, unique à chaque disque fabriqué.
    [[nodiscard]] const std::array<std::uint8_t, 32>& hash() const noexcept { return hash_; }

private:
    struct Contents {
        std::vector<std::uint8_t> image;
        DiskRegion region;
        std::array<std::uint8_t, DiskGeometry::largest_sector> description;
        DiskGeometry geometry;
    };
    [[nodiscard]] static Contents read(std::vector<std::uint8_t> image);
    explicit Disk(Contents contents);

    std::vector<std::uint8_t> image_;
    DiskRegion region_;
    std::array<std::uint8_t, DiskGeometry::largest_sector> description_;
    DiskGeometry geometry_;
    std::array<std::uint8_t, 32> hash_;
    std::size_t changed_from_ = 0, changed_to_ = 0; // dans l'image
};

} // namespace ravenemu::n64
