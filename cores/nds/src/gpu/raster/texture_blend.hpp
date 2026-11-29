#pragma once

#include "gpu/raster/texture_sampler.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

// Couleur d'un point de polygone (GBATEK, « DS 3D Texture Blending ») :
// couleur du sommet (Rv, Gv, Bv, alpha Av du polygone) et texel (Rt, Gt, Bt,
// At), sur 6 bits, les alphas de 5 bits étant étendus comme les couleurs.
// - modulation (mode 0) : ((T + 1) × (V + 1) - 1) / 64, alpha compris ;
// - décalque (mode 1) : (T × At + V × (63 - At)) / 64, V si At = 0, T si
//   At = 31 ; alpha Av ;
// - toon (mode 2, DISP3DCNT bit 1 à 0) : la modulation, avec à la place de
//   V la couleur de TOON_TABLE indexée par Rv ;
// - surbrillance (mode 2, bit 1 à 1) : le toon, plus la couleur de la table,
//   bornée à 63.
// Sans texture (format 0, ou DISP3DCNT bit 0 à 0), le texel vaut blanc
// opaque, et le décalque se fait en modulation : le point prend la couleur du
// sommet (GBATEK : « To use only the Vertex Color: Select No Texture »).
// Choix de RavenCore, faute de détail dans GBATEK : Rv sur 6 bits indexe la
// table par ses 5 bits hauts ; le toon et la surbrillance sans texture
// utilisent le texel blanc.
namespace ravenemu::nds {

struct Shade {
    std::array<std::uint8_t, 3> color{};  // 6 bits
    std::uint8_t alpha{};                 // 5 bits
};

constexpr unsigned modulate(unsigned texture, unsigned vertex) noexcept { return ((texture + 1) * (vertex + 1) - 1) / 64; }

constexpr Shade modulation(const Texel& texel, const std::array<std::uint8_t, 3>& color, unsigned alpha) noexcept {
    Shade shade;
    for (unsigned index = 0; index < 3; ++index) shade.color[index] = static_cast<std::uint8_t>(modulate(texel.color[index], color[index]));
    shade.alpha = static_cast<std::uint8_t>(modulate(expand_component(texel.alpha), expand_component(alpha)) >> 1U);
    return shade;
}

constexpr Shade decal(const Texel& texel, const std::array<std::uint8_t, 3>& color, unsigned alpha) noexcept {
    Shade shade{color, static_cast<std::uint8_t>(alpha)};
    if (texel.alpha == 0) return shade;
    if (texel.alpha == 31) {
        shade.color = texel.color;
        return shade;
    }
    const unsigned ratio = expand_component(texel.alpha);
    for (unsigned index = 0; index < 3; ++index)
        shade.color[index] = static_cast<std::uint8_t>((texel.color[index] * ratio + color[index] * (63 - ratio)) / 64);
    return shade;
}

// Toon ou surbrillance : `table` est la couleur de TOON_TABLE indexée par Rv.
constexpr Shade toon(const Texel& texel, const std::array<std::uint8_t, 3>& table, unsigned alpha, bool highlight) noexcept {
    auto shade = modulation(texel, table, alpha);
    if (highlight)
        for (unsigned index = 0; index < 3; ++index)
            shade.color[index] = static_cast<std::uint8_t>(std::min(63U, unsigned{shade.color[index]} + table[index]));
    return shade;
}

} // namespace ravenemu::nds
