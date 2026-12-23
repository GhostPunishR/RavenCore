#pragma once

#include "ppu/vram.hpp"

#include <array>
#include <cstdint>

// Lecture d'un texel (GBATEK, « DS 3D Texture Attributes », « DS 3D Texture
// Formats ») dans les emplacements de VRAM des textures et de leurs palettes :
// - TEXIMAGE_PARAM : adresse (× 8), taille de 8 à 1024 texels par côté,
//   répétition ou bornage, retournement, format, couleur 0 transparente ;
// - PLTT_BASE : palette, par pas de 16 octets (8 pour 4 couleurs) ;
// - formats : A3I5, 4, 16 et 256 couleurs, compressé 4 × 4, A5I3, direct.
// Choix de RavenCore, faute de détail dans GBATEK : l'adresse du texel boucle
// sur les 512 Kio des textures ; les couleurs mélangées du format compressé
// se calculent sur 5 bits par composante, arrondies vers le bas ; les blocs
// d'un emplacement 1 ou 3 prennent leurs index comme ceux de l'emplacement
// 0 ou 2.
namespace ravenemu::nds {

struct Texel {
    std::array<std::uint8_t, 3> color{};  // 6 bits par composante
    std::uint8_t alpha{};                 // 5 bits ; 0 : transparent
};

// Couleur BGR555 d'un texel et son alpha, avant l'extension à 6 bits.
struct RawTexel {
    std::uint16_t color{};
    std::uint8_t alpha{};
};

// Texture d'un polygone, décodée une fois pour tous ses points : taille,
// répétition, retournement, adresse, format et palette.
struct TextureView {
    unsigned width{};
    unsigned height{};
    unsigned width_shift{};   // log2 de la largeur
    unsigned height_shift{};  // log2 de la hauteur
    bool repeat_s{};
    bool repeat_t{};
    bool flip_s{};
    bool flip_t{};
    std::uint32_t base{};
    unsigned format{};
    bool color0_transparent{};
    std::uint32_t palette_base{};
};
inline constexpr TextureView no_texture{};  // format 0 : blanc opaque
[[nodiscard]] TextureView texture_view(std::uint32_t parameters, std::uint32_t palette_base) noexcept;

// Texel de la colonne x et de la ligne y, déjà ramenées dans la texture.
[[nodiscard]] RawTexel read_texel(const Vram& vram, const TextureView& texture, std::uint32_t x, std::uint32_t y) noexcept;
// Texel en (s, t), 4 bits de fraction.
[[nodiscard]] Texel sample_texture(const Vram& vram, const TextureView& texture, std::int32_t s, std::int32_t t) noexcept;
[[nodiscard]] Texel sample_texture(const Vram& vram, std::uint32_t parameters, std::uint32_t palette_base, std::int32_t s,
                                   std::int32_t t) noexcept;

// A3I5 : alpha de 3 bits, étendu à 5 : A × 4 + A / 2.
constexpr std::uint32_t a3i5_alpha(std::uint32_t value) noexcept { return (value >> 5U) * 4 + (value >> 6U); }

// Composante de 5 bits étendue à 6 : 0 reste 0, sinon X × 2 + 1.
constexpr std::uint8_t expand_component(std::uint32_t five) noexcept {
    return static_cast<std::uint8_t>(five == 0 ? 0 : five * 2 + 1);
}
// Couleur BGR555 étendue à 6 bits par composante.
constexpr std::array<std::uint8_t, 3> expand_color(std::uint32_t color) noexcept {
    return {expand_component(color & 31U), expand_component((color >> 5U) & 31U), expand_component((color >> 10U) & 31U)};
}

} // namespace ravenemu::nds
