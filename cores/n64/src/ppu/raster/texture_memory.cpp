#include "ppu/raster/texture_memory.hpp"

#include <algorithm>
#include <span>

namespace ravenemu::n64 {

namespace {

[[nodiscard]] bool split_in_halves(const Tile& tile) noexcept {
    return tile.format == TexelFormat::yuv || tile.size == TexelSize::bits32;
}

// Où va le mot de 64 bits numéro `word` d'une ligne de l'image, en octets
// depuis le début de cette ligne. L'unité de texture compte en points : si
// l'image et le descripteur n'annoncent pas la même taille, les mots
// s'écartent ou se recouvrent. Un point d'une texture coupée en deux prend
// deux octets dans chaque moitié, ou un seul pour YUV.
[[nodiscard]] std::uint32_t target_offset(const ImageDescriptor& image, const Tile& tile, std::uint32_t word) noexcept {
    const std::uint32_t texels = word * (16U >> static_cast<unsigned>(image.size));
    const TexelSize stored = tile.format == TexelFormat::yuv ? TexelSize::bits8 : std::min(tile.size, TexelSize::bits16);
    return texel_bytes(stored, texels) & ~(split_in_halves(tile) ? 3U : 7U);
}

// Adresse du point (s, t) d'une image de la mémoire centrale.
[[nodiscard]] std::uint32_t source_address(const ImageDescriptor& image, std::uint32_t s, std::uint32_t t) noexcept {
    return image.address + texel_bytes(image.size, t * image.width + s);
}

[[nodiscard]] std::array<std::uint8_t, 8> read_word(const RdramCells& ram, std::uint32_t address) noexcept {
    std::array<std::uint8_t, 8> word;
    ram.copy_out(address & 0x00FFFFFFU, word);
    return word;
}

// Points d'une ligne de LOAD_TILE ou de LOAD_TLUT, et de LOAD_BLOCK.
[[nodiscard]] std::uint32_t row_texels(const TextureLoad& load) noexcept { return ((load.s_high >> 2U) - (load.s_low >> 2U) + 1U) & 0x3FFU; }
[[nodiscard]] std::uint32_t block_texels(const TextureLoad& load) noexcept { return ((load.s_high - load.s_low) & 0xFFFU) + 1U; }
[[nodiscard]] std::uint32_t words_of(const ImageDescriptor& image, std::uint32_t texels) noexcept { return (texel_bytes(image.size, texels) + 7U) / 8U; }
// Octets entre deux couleurs d'une palette.
[[nodiscard]] std::uint32_t palette_step(const ImageDescriptor& image) noexcept { return image.size == TexelSize::bits16 ? 2U : 8U; }
[[nodiscard]] std::uint32_t palette_entries(const ImageDescriptor& image, const TextureLoad& load) noexcept {
    const std::uint32_t step = palette_step(image);
    return (texel_bytes(image.size, row_texels(load)) + step - 1U) / step;
}

} // namespace

TextureSource texture_source(const ImageDescriptor& image, LoadKind kind, const TextureLoad& load) noexcept {
    const std::uint32_t top = load.t_low >> 2U;
    const std::uint32_t bottom = load.t_high >> 2U;
    switch (kind) {
    case LoadKind::tile: {
        if (bottom < top) return {};
        const std::uint32_t start = source_address(image, load.s_low >> 2U, top);
        return {start, source_address(image, load.s_low >> 2U, bottom) - start + words_of(image, row_texels(load)) * 8U};
    }
    case LoadKind::block: return {source_address(image, load.s_low, load.t_low), words_of(image, block_texels(load)) * 8U};
    default: return {source_address(image, load.s_low >> 2U, top) & ~1U, palette_entries(image, load) * palette_step(image)};
    }
}

void TextureMemory::store(const Word& word, std::uint32_t target, bool odd_line, const Tile& tile) noexcept {
    const std::uint32_t swap = odd_line ? 4U : 0U;
    if (!split_in_halves(tile)) {
        for (std::uint32_t byte = 0; byte < 8; ++byte) bytes_[((target + byte) ^ swap) & (size - 1U)] = word[byte];
        return;
    }
    // Quatre octets vont dans chaque moitié : une paire sur deux pour une
    // texture à 32 bits, un octet sur deux pour YUV.
    const bool yuv = tile.format == TexelFormat::yuv;
    for (std::uint32_t byte = 0; byte < 4; ++byte) {
        const std::uint32_t at = ((target + byte) ^ swap) & (upper_half - 1U);
        const std::uint32_t low = yuv ? byte * 2U : byte + (byte & 2U);
        bytes_[at] = word[low];
        bytes_[at + upper_half] = word[low + (yuv ? 1U : 2U)];
    }
}

void TextureMemory::load_tile(const RdramCells& ram, const ImageDescriptor& image, const Tile& tile, const TextureLoad& load) noexcept {
    const std::uint32_t first = load.s_low >> 2U;
    const std::uint32_t words = words_of(image, row_texels(load));
    const std::uint32_t top = load.t_low >> 2U;
    const std::uint32_t bottom = load.t_high >> 2U;
    for (std::uint32_t t = top; t <= bottom; ++t) {
        const std::uint32_t line = t - top;
        const std::uint32_t source = source_address(image, first, t);
        const std::uint32_t target = tile.address + line * tile.pitch;
        for (std::uint32_t word = 0; word < words; ++word) {
            store(read_word(ram, source + word * 8U), target + target_offset(image, tile, word), (line & 1U) != 0, tile);
        }
    }
}

void TextureMemory::load_block(const RdramCells& ram, const ImageDescriptor& image, const Tile& tile, const TextureLoad& load) noexcept {
    const std::uint32_t words = words_of(image, block_texels(load));
    const std::uint32_t source = source_address(image, load.s_low, load.t_low);
    std::uint32_t line = 0; // en 1.11
    for (std::uint32_t word = 0; word < words; ++word) {
        const std::uint32_t target = tile.address + (line >> 11U) * tile.pitch + target_offset(image, tile, word);
        store(read_word(ram, source + word * 8U), target, ((line >> 11U) & 1U) != 0, tile);
        line += load.t_high;
    }
}

// Une couleur remplit un mot de 64 bits. Une image à 16 bits en donne une par
// point ; les autres, une par mot de 64 bits, la première de chacun.
void TextureMemory::load_palette(const RdramCells& ram, const ImageDescriptor& image, const Tile& tile, const TextureLoad& load) noexcept {
    const std::uint32_t source = source_address(image, load.s_low >> 2U, load.t_low >> 2U);
    const std::uint32_t step = palette_step(image);
    const std::uint32_t entries = palette_entries(image, load);
    for (std::uint32_t entry = 0; entry < entries; ++entry) {
        const auto color = ram.read<std::uint16_t>((source + entry * step) & 0x00FFFFFEU);
        Word word;
        for (std::uint32_t copy = 0; copy < 8; copy += 2) store_big_endian(word.data() + copy, color);
        store(word, tile.address + target_offset(image, tile, entry * 4U), false, tile);
    }
}

} // namespace ravenemu::n64
