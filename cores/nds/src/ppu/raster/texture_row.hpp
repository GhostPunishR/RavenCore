#pragma once

#include "ppu/raster/render_pixel.hpp"
#include "ppu/raster/texture_sampler.hpp"
#include "ppu/vram.hpp"

#include <array>
#include <cstdint>

// Texels d'une ligne de points : les mêmes que `read_texel`, mais lus sans
// passer par la projection de la VRAM quand la texture et sa palette se
// suivent chacune dans une banque, le cas courant.
namespace ravenemu::nds {

class TextureRow {
public:
    // Texture d'un polygone, ou `no_texture`.
    void select(const Vram& vram, const TextureView& texture) noexcept;
    // Texels des points d'indice [begin, end[ que `wanted` retient.
    void read(const std::array<std::int32_t, render_width>& s, const std::array<std::int32_t, render_width>& t,
              const std::array<std::uint8_t, render_width>& wanted, unsigned begin, unsigned end) noexcept;

    std::array<std::uint16_t, render_width> color;  // BGR555
    std::array<std::uint8_t, render_width> alpha;   // 5 bits

private:
    template <typename Read>
    void read_each(const std::array<std::uint8_t, render_width>& wanted, unsigned begin, unsigned end, Read one) noexcept;
    void read_direct(const std::array<std::uint8_t, render_width>& wanted, unsigned begin, unsigned end) noexcept;

    const Vram* vram_{};
    TextureView texture_;
    const std::uint8_t* texels_{};  // nullptr : par read_texel
    const std::uint8_t* palette_{};
    std::array<std::uint32_t, render_width> column_;
    std::array<std::uint32_t, render_width> line_;
};

} // namespace ravenemu::nds
