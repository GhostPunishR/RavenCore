#pragma once

#include "memory/rdram_cells.hpp"
#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/tile.hpp"

#include <cstdint>

// L'image où l'on trace : 8, 16 ou 32 bits par point. À 16 bits, la couverture
// d'un point, de zéro à sept, prend le bit d'alpha et les deux bits cachés ; à
// 32 bits, les trois bits de poids fort de l'alpha.
namespace ravenemu::n64 {

class ColorImage {
public:
    ColorImage(RdramCells& ram, const ImageDescriptor& image) noexcept : ram_(ram), image_(image) {}

    void read_coverage(FragmentBatch& batch) const noexcept;
    // Les trois couleurs, sur huit bits ; à 16 bits, les trois bits de poids
    // faible restent nuls.
    void read_colors(const FragmentBatch& batch, ColorLanes& colors) const noexcept;
    void write(const FragmentBatch& batch, const ColorLanes& colors, const Lane<std::uint8_t>& coverage,
               const Lane<std::uint8_t>& written) const noexcept;

    // Écrit un point de 8, 16 ou 32 bits tel quel, pour les modes de copie et
    // de remplissage.
    void write_raw(std::uint32_t pixel, std::uint32_t value) const noexcept;
    // Remplit `count` points à la suite avec un motif de 32 bits.
    void fill_row(std::uint32_t pixel, std::uint32_t count, std::uint32_t color) const noexcept;

private:
    [[nodiscard]] static std::uint32_t address(const ImageDescriptor& image, std::uint32_t pixel) noexcept {
        return (image.address + texel_bytes(image.size, pixel)) & 0x00FFFFFFU;
    }

    RdramCells& ram_;
    const ImageDescriptor& image_;
};

} // namespace ravenemu::n64
