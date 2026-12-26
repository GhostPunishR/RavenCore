#pragma once

#include "ppu/raster/fragment_batch.hpp"
#include "ppu/raster/render_modes.hpp"
#include "ppu/raster/texture_memory.hpp"

#include <cstddef>
#include <cstdint>

// Lecture d'un lot de points d'une texture, dans tous les formats du RDP.
namespace ravenemu::n64 {

// Rouge, vert, bleu, alpha, du poids fort au poids faible. Pour une texture
// YUV : U, V, Y, Y, tels que la conversion les attend.
using PackedTexel = std::uint32_t;

// Lit les points (s[i], t[i]), déjà repliés dans la texture.
using TexelReader = void (*)(const TextureMemory& memory, const Tile& tile, const Lane<std::int32_t>& s, const Lane<std::int32_t>& t,
                             std::size_t count, Lane<PackedTexel>& texels) noexcept;

[[nodiscard]] TexelReader select_texel_reader(const Tile& tile, const RenderModes& modes) noexcept;

} // namespace ravenemu::n64
