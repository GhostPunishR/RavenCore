#pragma once

#include "memory/rdram_cells.hpp"
#include "ppu/raster/tile.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

// TMEM : les 4 Kio où le RDP garde ses textures, et les commandes qui la
// remplissent. Une ligne impaire y a ses mots de 32 bits échangés deux à deux,
// pour que quatre points voisins viennent de quatre banques différentes.
//
// Une texture à 32 bits par point est coupée en deux : rouge et vert dans la
// moitié basse, bleu et alpha dans la moitié haute. Une texture YUV aussi :
// U et V en bas, Y en haut. Avec une palette, celle-ci occupe la moitié haute,
// chaque couleur répétée quatre fois.
namespace ravenemu::n64 {

// Le rectangle, ou la suite de points, d'une commande de chargement.
struct TextureLoad {
    std::uint16_t s_low = 0;
    std::uint16_t t_low = 0;
    std::uint16_t s_high = 0;
    std::uint16_t t_high = 0; // pour LOAD_BLOCK, l'avance de ligne par mot de 64 bits, en 1.11
};

enum class LoadKind : std::uint8_t { palette, block, tile };

// Ce qu'un chargement lit de l'image : `bytes` à la suite, lignes sautées
// comprises.
struct TextureSource {
    std::uint32_t address = 0;
    std::uint32_t bytes = 0;
};
[[nodiscard]] TextureSource texture_source(const ImageDescriptor& image, LoadKind kind, const TextureLoad& load) noexcept;

class TextureMemory {
public:
    static constexpr std::uint32_t size = 4096;
    static constexpr std::uint32_t upper_half = 2048;

    void load_tile(const RdramCells& ram, const ImageDescriptor& image, const Tile& tile, const TextureLoad& load) noexcept;
    void load_block(const RdramCells& ram, const ImageDescriptor& image, const Tile& tile, const TextureLoad& load) noexcept;
    void load_palette(const RdramCells& ram, const ImageDescriptor& image, const Tile& tile, const TextureLoad& load) noexcept;

    // `address` se replie sur les 4 Kio ; pour 16 bits, il est pair.
    [[nodiscard]] std::uint8_t byte(std::uint32_t address) const noexcept { return bytes_[address & (size - 1U)]; }
    [[nodiscard]] std::uint16_t half(std::uint32_t address) const noexcept {
        return load_big_endian<std::uint16_t>(bytes_.data() + (address & (size - 2U)));
    }
    [[nodiscard]] std::uint16_t palette_entry(std::uint32_t index) const noexcept { return half(upper_half + index * 8U); }

    template <class Archive>
    void serialize(Archive& archive) { archive(bytes_); }

private:
    using Word = std::array<std::uint8_t, 8>;

    // Range un mot de 64 bits, en deux moitiés si le format le demande.
    void store(const Word& word, std::uint32_t target, bool odd_line, const Tile& tile) noexcept;

    alignas(8) std::array<std::uint8_t, size> bytes_{};
};

} // namespace ravenemu::n64
