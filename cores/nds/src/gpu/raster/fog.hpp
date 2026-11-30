#pragma once

#include "gpu/raster/render_pixel.hpp"
#include "gpu/raster/render_registers.hpp"

#include <cstdint>

// Brouillard (GBATEK, « FOG_COLOR », « FOG_OFFSET », « FOG_TABLE »),
// DISP3DCNT bit 7, sur les points dont le drapeau de brouillard est posé :
// - bornes : FOG_OFFSET + FOG_STEP × (n + 1), FOG_STEP = 400h >> DISP3DCNT
//   bits 8-11 ; densité FOG_TABLE[0] avant la première, [31] après la
//   dernière, interpolée entre deux bornes ; 127 vaut 128 ;
// - point = (brouillard × densité + point × (128 - densité)) / 128, pour
//   l'alpha seul avec DISP3DCNT bit 6 ;
// - avant la première borne, l'alpha du brouillard vaut 31 (GBATEK, « Fog
//   Glitch »).
// Choix de RavenCore, faute de détail dans GBATEK : la profondeur de 24 bits
// se compare aux bornes sur 15 bits (profondeur / 200h, comme CLEAR_DEPTH) ;
// le brouillard s'applique après les contours.
namespace ravenemu::nds {

// Densité (0 à 128) à la profondeur `depth` (24 bits).
[[nodiscard]] unsigned fog_density(const RenderRegisters& registers, std::uint32_t display_control, std::uint32_t depth) noexcept;
void apply_fog(RenderImage image, const RenderRegisters& registers, std::uint32_t display_control) noexcept;

} // namespace ravenemu::nds
