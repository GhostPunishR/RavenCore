#include "ppu/raster/texture_unit.hpp"

#include "ppu/raster/texel_reader.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>

namespace ravenemu::n64 {

namespace {

void unpack(const Lane<PackedTexel>& texels, std::size_t count, ColorLanes& out) noexcept {
    for (unsigned channel = 0; channel < 4; ++channel) {
        const unsigned shift = 24U - 8U * channel;
        for (std::size_t i = 0; i < count; ++i) out[channel][i] = static_cast<std::int16_t>((texels[i] >> shift) & 0xFFU);
    }
}

[[nodiscard]] bool all_zero(const Lane<std::int32_t>& values, std::size_t count) noexcept {
    std::int32_t any = 0;
    for (std::size_t i = 0; i < count; ++i) any |= values[i];
    return any == 0;
}

} // namespace

void TextureUnit::begin(TextureNeeds needs, unsigned tile, unsigned highest_level, const TextureSlopes& slopes) noexcept {
    needs_ = needs;
    tile_ = tile;
    highest_level_ = highest_level;
    slopes_ = slopes;
}

void TextureUnit::run(FragmentBatch& batch) const noexcept {
    if (!needs_.any()) return;
    const RenderModes& modes = state_.modes;
    TextureCoordinates at;
    project_coordinates(batch.s, batch.t, batch.w, modes.perspective, batch.count, at);

    const bool by_level = modes.level_of_detail || needs_.level_fraction;
    TileLane first;
    TileLane second;
    if (by_level) select_levels(batch, at, first, second);
    // Le même circuit filtre ou convertit : jamais les deux dans un cycle.
    const auto fetch = [&](const TextureCoordinates& where, unsigned cycle, ColorLanes& out) {
        const bool filtered = modes.filtered && modes.color_texture[cycle];
        if (by_level) {
            sample_levels(where, cycle == 0 ? first : second, filtered, batch.count, out);
        } else {
            sample(where, (tile_ + cycle) & 7U, filtered, batch.count, out);
        }
        if (!modes.color_texture[cycle]) convert(out, batch.count, out);
    };
    // Le second texel peut n'être que le premier, converti.
    const bool convert_first = needs_.texel1 && !modes.color_texture[1] && modes.convert_previous;
    if (needs_.texel0 || convert_first) fetch(at, 0, batch.texel0);
    if (convert_first) {
        convert(batch.texel0, batch.count, batch.texel1);
    } else if (needs_.texel1) {
        fetch(at, 1, batch.texel1);
    }
    if (needs_.next_texel0) {
        TextureCoordinates beside;
        step_coordinates(batch, slopes_.across, beside);
        fetch(beside, 0, batch.next_texel0);
    }
}

void TextureUnit::step_coordinates(const FragmentBatch& batch, const std::array<std::int32_t, 3>& slope,
                                   TextureCoordinates& out) const noexcept {
    const auto step = [&batch](const Lane<std::int32_t>& from, std::int32_t by, Lane<std::int32_t>& to) {
        for (std::size_t i = 0; i < batch.count; ++i) {
            to[i] = static_cast<std::int32_t>(static_cast<std::uint32_t>(from[i]) + static_cast<std::uint32_t>(by));
        }
    };
    Lane<std::int32_t> s;
    Lane<std::int32_t> t;
    Lane<std::int32_t> w;
    step(batch.s, slope[0], s);
    step(batch.t, slope[1], t);
    step(batch.w, slope[2], w);
    project_coordinates(s, t, w, state_.modes.perspective, batch.count, out);
}

void TextureUnit::select_levels(FragmentBatch& batch, const TextureCoordinates& at, TileLane& first, TileLane& second) const noexcept {
    const RenderModes& modes = state_.modes;
    // Le plus grand écart entre un point et ses voisins de droite et d'en bas.
    Lane<std::int32_t> stretch;
    stretch.fill(0);
    for (const auto* slope : {&slopes_.across, &slopes_.down}) {
        TextureCoordinates beside;
        step_coordinates(batch, *slope, beside);
        for (std::size_t i = 0; i < batch.count; ++i) {
            stretch[i] = std::max({stretch[i], std::abs(beside.s[i] - at.s[i]), std::abs(beside.t[i] - at.t[i])});
        }
    }

    for (std::size_t i = 0; i < batch.count; ++i) {
        const std::int32_t level_of_detail = std::min(std::max<std::int32_t>(stretch[i], state_.minimum_level), 0x7FFF);
        const bool magnified = level_of_detail < 32; // moins d'un texel par point
        const auto texels = static_cast<std::uint32_t>(level_of_detail) >> 5U;
        const unsigned level = magnified ? 0U : static_cast<unsigned>(std::bit_width(texels)) - 1U;
        const bool distant = level_of_detail >= 0x2000 || level >= highest_level_;
        std::int32_t fraction = ((level_of_detail << 3) >> level) & 0xFF;
        if (magnified) {
            if (modes.sharpen) {
                fraction -= 0x100;
            } else if (!modes.detail) {
                fraction = distant ? 0xFF : 0;
            }
        } else if (distant) {
            fraction = 0xFF;
        }
        batch.level_fraction[i] = static_cast<std::int16_t>(fraction);

        if (!modes.level_of_detail) {
            first[i] = static_cast<std::uint8_t>(tile_);
            second[i] = static_cast<std::uint8_t>((tile_ + 1U) & 7U);
            continue;
        }
        // Le premier descripteur d'une texture détaillée est le grain ajouté de
        // près ; les niveaux ordinaires viennent après.
        const unsigned base = tile_ + (distant ? highest_level_ : level);
        const bool near_grain = modes.detail && magnified;
        const unsigned nearer = base + (modes.detail && !magnified ? 1U : 0U);
        const bool same = distant || (!modes.sharpen && !modes.detail && magnified);
        first[i] = static_cast<std::uint8_t>(nearer & 7U);
        second[i] = static_cast<std::uint8_t>((nearer + (same && !near_grain ? 0U : 1U)) & 7U);
    }
}

void TextureUnit::sample(const TextureCoordinates& at, unsigned tile, bool filtered, std::size_t count, ColorLanes& out) const noexcept {
    const Tile& descriptor = state_.tiles[tile];
    AxisSamples s;
    AxisSamples t;
    wrap_axis(descriptor.s, at.s, count, s);
    wrap_axis(descriptor.t, at.t, count, t);
    if (filtered && !(all_zero(s.fraction, count) && all_zero(t.fraction, count))) {
        filter(descriptor, s, t, count, out);
        return;
    }
    Lane<PackedTexel> texels;
    select_texel_reader(descriptor, state_.modes)(memory_, descriptor, s.first, t.first, count, texels);
    unpack(texels, count, out);
}

// Des points de niveaux différents : chaque niveau est lu à part.
void TextureUnit::sample_levels(const TextureCoordinates& at, const TileLane& tiles, bool filtered, std::size_t count, ColorLanes& out) const noexcept {
    unsigned used = 0;
    for (std::size_t i = 0; i < count; ++i) used |= 1U << tiles[i];
    if (std::has_single_bit(used)) {
        sample(at, tiles[0], filtered, count, out);
        return;
    }
    for (unsigned tile = 0; tile < 8; ++tile) {
        if ((used & (1U << tile)) == 0) continue;
        TextureCoordinates chosen;
        Lane<std::uint8_t> origin;
        std::size_t kept = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (tiles[i] != tile) continue;
            chosen.s[kept] = at.s[i];
            chosen.t[kept] = at.t[i];
            origin[kept++] = static_cast<std::uint8_t>(i);
        }
        ColorLanes colors;
        sample(chosen, tile, filtered, kept, colors);
        for (unsigned channel = 0; channel < 4; ++channel) {
            for (std::size_t i = 0; i < kept; ++i) out[channel][origin[i]] = colors[channel][i];
        }
    }
}

// Le filtre du RDP ne lit que trois des quatre points voisins : ceux du
// triangle, au-dessus ou au-dessous de la diagonale, où tombe la coordonnée.
void TextureUnit::filter(const Tile& tile, const AxisSamples& s, const AxisSamples& t, std::size_t count, ColorLanes& out) const noexcept {
    Lane<std::int32_t> corner_s;
    Lane<std::int32_t> corner_t;
    Lane<std::int32_t> beside_s;
    Lane<std::int32_t> beside_t;
    Lane<std::int16_t> weight_s;
    Lane<std::int16_t> weight_t;
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t far_side = -static_cast<std::int32_t>(s.fraction[i] + t.fraction[i] >= 32); // masque
        const std::int32_t swap_s = (s.first[i] ^ s.second[i]) & far_side;
        const std::int32_t swap_t = (t.first[i] ^ t.second[i]) & far_side;
        corner_s[i] = s.first[i] ^ swap_s;
        beside_s[i] = s.second[i] ^ swap_s;
        corner_t[i] = t.first[i] ^ swap_t;
        beside_t[i] = t.second[i] ^ swap_t;
        // 32 - f au-delà de la diagonale, f en deçà.
        weight_s[i] = static_cast<std::int16_t>((s.fraction[i] ^ far_side) + (far_side & 33));
        weight_t[i] = static_cast<std::int16_t>((t.fraction[i] ^ far_side) + (far_side & 33));
    }
    const TexelReader read = select_texel_reader(tile, state_.modes);
    Lane<PackedTexel> corner;
    Lane<PackedTexel> along_s;
    Lane<PackedTexel> along_t;
    read(memory_, tile, corner_s, corner_t, count, corner);
    read(memory_, tile, beside_s, corner_t, count, along_s);
    read(memory_, tile, corner_s, beside_t, count, along_t);
    for (unsigned channel = 0; channel < 4; ++channel) {
        const unsigned shift = 24U - 8U * channel;
        for (std::size_t i = 0; i < count; ++i) {
            const auto base = static_cast<std::int16_t>((corner[i] >> shift) & 0xFFU);
            const auto slope_s = static_cast<std::int16_t>(static_cast<std::int16_t>((along_s[i] >> shift) & 0xFFU) - base);
            const auto slope_t = static_cast<std::int16_t>(static_cast<std::int16_t>((along_t[i] >> shift) & 0xFFU) - base);
            out[channel][i] = static_cast<std::int16_t>(base + ((slope_s * weight_s[i] + slope_t * weight_t[i] + 16) >> 5));
        }
    }
    if (state_.modes.middle_average) average_middles(tile, s, t, count, out);
}

// Au milieu exact de quatre points, ce mode en prend la moyenne.
void TextureUnit::average_middles(const Tile& tile, const AxisSamples& s, const AxisSamples& t, std::size_t count, ColorLanes& out) const noexcept {
    std::array<Lane<PackedTexel>, 4> corners;
    const TexelReader read = select_texel_reader(tile, state_.modes);
    read(memory_, tile, s.first, t.first, count, corners[0]);
    read(memory_, tile, s.second, t.first, count, corners[1]);
    read(memory_, tile, s.first, t.second, count, corners[2]);
    read(memory_, tile, s.second, t.second, count, corners[3]);
    for (std::size_t i = 0; i < count; ++i) {
        if (s.fraction[i] != 16 || t.fraction[i] != 16) continue;
        for (unsigned channel = 0; channel < 4; ++channel) {
            std::uint32_t sum = 2;
            for (const auto& corner : corners) sum += (corner[i] >> (24U - 8U * channel)) & 0xFFU;
            out[channel][i] = static_cast<std::int16_t>(sum >> 2U);
        }
    }
}

// U, V et Y arrivent à la place du rouge, du vert et du bleu.
void TextureUnit::convert(const ColorLanes& source, std::size_t count, ColorLanes& out) const noexcept {
    const std::int32_t red_v = state_.convert[0];
    const std::int32_t green_u = state_.convert[1];
    const std::int32_t green_v = state_.convert[2];
    const std::int32_t blue_u = state_.convert[3];
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t u = source[0][i] - 128;
        const std::int32_t v = source[1][i] - 128;
        const std::int32_t luma = source[2][i];
        out[0][i] = static_cast<std::int16_t>(luma + ((red_v * v + 128) >> 8));
        out[1][i] = static_cast<std::int16_t>(luma + ((green_u * u + green_v * v + 128) >> 8));
        out[2][i] = static_cast<std::int16_t>(luma + ((blue_u * u + 128) >> 8));
        out[3][i] = static_cast<std::int16_t>(luma);
    }
}

} // namespace ravenemu::n64
