#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Où se trouve chaque bloc d'un disque 64DD. Un disque a deux faces de 1175
// pistes, une piste deux blocs, un bloc 85 secteurs pour les données. Plus une
// piste est près du bord, plus ses secteurs sont grands : chaque face est
// partagée en huit bandes, et la face 1 commence une taille plus bas.
//
// Le lecteur ne connaît que des pistes. Les jeux, eux, numérotent les blocs de 0
// à 4315, dans un ordre qui dépend du type du disque et qui saute les pistes
// défectueuses, notées sur le disque même.
namespace ravenemu::n64 {

class DiskGeometry {
public:
    static constexpr std::size_t head_count = 2;
    static constexpr std::size_t track_count = 1175;
    static constexpr std::size_t blocks_per_track = 2;
    static constexpr std::size_t user_sectors = 85;
    static constexpr std::size_t block_count = 4316;
    // Les premiers blocs décrivent le disque ; les jeux comptent à partir du suivant.
    static constexpr std::size_t system_block_count = 24;
    static constexpr std::size_t largest_sector = 232;
    static constexpr unsigned last_type = 6;
    // Tous les blocs numérotés, puis toutes les pistes, défectueuses comprises.
    static constexpr std::size_t numbered_size = 0x3DEC800;
    static constexpr std::size_t physical_size = 0x435B0C0;

    // Description du disque (« System Data ») : la liste des pistes défectueuses
    // de chaque bande commence en 0x20, et ses bornes sont en 0x08.
    static constexpr std::size_t defect_bounds = 0x08;
    static constexpr std::size_t defect_list = 0x20;

    // `description` : au moins jusqu'à la fin de la liste des défauts, 0xC0.
    DiskGeometry(unsigned disk_type, std::span<const std::uint8_t> description) noexcept;

    // Le numéro du bloc à cette place, s'il en a un.
    [[nodiscard]] std::optional<std::size_t> block_at(std::size_t head, std::size_t track, std::size_t half) const noexcept;
    // Sa place dans une image rangée par numéros. Accepte `block_count` : la fin.
    [[nodiscard]] std::size_t offset(std::size_t block) const noexcept { return offsets_[block]; }
    [[nodiscard]] std::size_t sector_size(std::size_t block) const noexcept { return (offsets_[block + 1] - offsets_[block]) / user_sectors; }
    // Le premier bloc que les jeux peuvent écrire ; `block_count` si tout est figé.
    [[nodiscard]] std::size_t first_writable() const noexcept { return first_writable_; }

    // Zones de 0, au bord, à 8 : la taille des secteurs, et ce qui est protégé.
    [[nodiscard]] static std::size_t zone_of(std::size_t head, std::size_t track) noexcept;
    [[nodiscard]] static std::size_t zone_sector_size(std::size_t zone) noexcept;
    [[nodiscard]] static constexpr bool zone_writable(std::size_t zone, unsigned disk_type) noexcept { return zone > 2U + disk_type; }

private:
    static constexpr std::uint16_t unnumbered = 0xFFFF;

    // Numérote les pistes saines d'une bande, à la suite.
    void number_band(std::size_t head, std::size_t band, std::span<const std::uint8_t> description) noexcept;

    using Track = std::array<std::uint16_t, blocks_per_track>;
    std::array<std::array<Track, track_count>, head_count> blocks_{};
    std::array<std::uint32_t, block_count + 1> offsets_{};
    std::size_t numbered_ = 0;
    std::size_t first_writable_ = block_count;
};

} // namespace ravenemu::n64
