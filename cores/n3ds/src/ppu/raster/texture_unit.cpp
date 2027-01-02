#include "ppu/raster/texture_unit.hpp"

#include "ppu/raster/shadow_map.hpp"
#include "ppu/tiling.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace ravenemu::n3ds {

namespace {

namespace reg = gpu_register;

constexpr std::int32_t unit = 256;  // huit bits de fraction

// Mélange de deux couleurs, `parts` allant de 0 à 256.
void mix(const PerFragment<Color>& first, const PerFragment<Color>& second, const PerFragment<std::int32_t>& parts, PerFragment<Color>& output) noexcept {
    static_assert(sizeof(Color) == 4);
    alignas(16) std::array<std::uint16_t, 4 * batch_size> weights;
    for (std::size_t index = 0; index < batch_size; ++index)
        for (std::size_t channel = 0; channel < 4; ++channel) weights[4 * index + channel] = static_cast<std::uint16_t>(parts[index]);
    const auto* a = reinterpret_cast<const std::uint8_t*>(first.data());
    const auto* b = reinterpret_cast<const std::uint8_t*>(second.data());
    alignas(16) std::array<std::uint8_t, 4 * batch_size> result;
    for (std::size_t index = 0; index < result.size(); ++index)
        result[index] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(a[index] * (256U - weights[index]) + b[index] * weights[index] + 128U) >> 8U);
    std::memcpy(output.data(), result.data(), result.size());
}

// Places dans la texture, avec huit bits de fraction. Un nombre démesuré ou invalide
// n'a plus de sens : il revient au bord.
[[nodiscard]] PerFragment<std::int32_t> fixed_positions(const PerFragment<float>& places, std::uint32_t size) noexcept {
    PerFragment<std::int32_t> positions;
    for (std::size_t index = 0; index < batch_size; ++index) {
        const auto scaled = places[index] * static_cast<float>(size) * static_cast<float>(unit);
        const auto sensible = std::fabs(scaled) < 1.0e9F ? scaled : 0.0F;
        const auto truncated = static_cast<std::int32_t>(sensible);
        positions[index] = truncated - (static_cast<float>(truncated) > sensible ? 1 : 0);  // arrondi vers le bas
    }
    return positions;
}

} // namespace

void TextureUnit::configure(const GpuRegisters& registers, std::uint32_t number) noexcept {
    const auto config = registers[reg::texture_config];
    const auto* unit = &registers[reg::texture_unit(number)];
    border_ = color_of(unit[0]);
    height_ = unit[1] & 0x7ffU;
    width_ = unit[1] >> 16U & 0x7ffU;
    const auto parameters = unit[2];
    magnified_ = (parameters >> 1U & 1U) != 0;
    minified_ = (parameters >> 2U & 1U) != 0;
    wrap_t_ = static_cast<Wrap>(parameters >> 8U & 3U);
    wrap_s_ = static_cast<Wrap>(parameters >> 12U & 3U);
    between_levels_ = (parameters >> 24U & 1U) != 0;
    type_ = number == 0 ? static_cast<Type>(std::min(parameters >> 28U & 7U, 5U)) : Type::flat;
    // Décalage signé de 13 bits, dont huit de fraction.
    bias_ = static_cast<float>(static_cast<std::int32_t>(unit[3] << 19U) >> 19) / 256.0F;
    last_level_ = unit[3] >> 16U & 15U;
    first_level_ = unit[3] >> 24U & 15U;
    addresses_[0] = (unit[4] & 0x0fff'ffffU) << 3U;
    if (number == 0)
        for (std::uint32_t face = 1; face < addresses_.size(); ++face)
            addresses_[face] = ((unit[4] & 0x0fc0'0000U) | (unit[4U + face] & 0x003f'ffffU)) << 3U;
    format_ = static_cast<TextureFormat>(registers[reg::texture_type(number)] & 15U);
    const bool shares_coordinates = number == 2 && (config >> 13U & 1U) != 0;
    coordinates_ = number == 0 ? semantic::texture_0 : number == 1 || shares_coordinates ? semantic::texture_1 : semantic::texture_2;
    const auto shadow = registers[reg::texture_shadow];
    shadow_divides_ = (shadow & 1U) == 0;
    shadow_bias_ = static_cast<float>(shadow & 0xff'fffeU) / static_cast<float>(1U << 24U);
    enabled_ = (config >> number & 1U) != 0 && width_ != 0 && height_ != 0 && type_ != Type::off;
    list_levels();
}

void TextureUnit::list_levels() noexcept {
    Image image{0, width_, height_};
    level_count_ = 0;
    levels_[level_count_++] = image;
    // Chaque niveau suit le précédent, deux fois plus petit dans chaque sens.
    while (image.width > 8 && image.height > 8) {
        image.address += image.width * image.height / 64U * tile_bytes(format_);
        image.width /= 2U;
        image.height /= 2U;
        levels_[level_count_++] = image;
    }
}

void TextureUnit::list_uses(MemoryUses& uses) const {
    const auto& smallest = level(std::max(first_level_, last_level_));
    // Les niveaux se suivent ; un pavé incomplet compte en entier.
    const auto size = smallest.address + ((smallest.width + 7U) / 8U) * ((smallest.height + 7U) / 8U) * tile_bytes(format_);
    const std::size_t faces = type_ == Type::cube || type_ == Type::shadow_cube ? addresses_.size() : 1U;
    for (std::size_t face = 0; face < faces; ++face) uses.add({addresses_[face], std::uint64_t{addresses_[face]} + size});
}

// --- Lecture ---

void TextureUnit::wrap(Positions& positions, std::uint32_t size, Wrap mode) noexcept {
    const auto whole = static_cast<std::int32_t>(size);
    const auto each = [&](auto&& function) {
        for (auto& position : positions) position = function(position);
    };
    const auto modulo = [&](std::int32_t period) {
        if (std::has_single_bit(size)) return each([mask = period - 1](std::int32_t position) { return position & mask; });
        each([period](std::int32_t position) {
            const auto rest = position % period;
            return rest < 0 ? rest + period : rest;
        });
    };
    switch (mode) {
    case Wrap::edge: return each([whole](std::int32_t position) { return std::min(std::max(position, 0), whole - 1); });
    case Wrap::border: return each([whole](std::int32_t position) { return position >= 0 && position < whole ? position : -1; });
    case Wrap::repeat: return modulo(whole);
    case Wrap::mirror:
        modulo(2 * whole);
        return each([whole](std::int32_t position) { return position < whole ? position : 2 * whole - 1 - position; });
    }
}

// Les texels d'une image : le pavé qui vient de servir sert souvent au suivant.
class TextureUnit::TexelReader {
public:
    TexelReader(TextureCache& cache, const TextureUnit& texture, const Image& image, std::uint32_t base) noexcept
        : cache_(cache), format_(texture.format_), address_(base + image.address), columns_(image.width / 8U),
          last_row_(static_cast<std::int32_t>(image.height) - 1), border_(texture.border_) {}

    // La première ligne en mémoire est celle du haut. Une place hors de l'image reste négative.
    void to_rows(Positions& positions) const noexcept {
        for (auto& position : positions) position = position < 0 ? position : last_row_ - position;
    }
    [[nodiscard]] Color at(std::int32_t column, std::int32_t row) {
        if (column < 0 || row < 0) return border_;
        return find(column, row).texels[place(column, row)];
    }
    // Le pavé qui contient toutes les places du masque, s'il n'y en a qu'un ; sinon, rien.
    [[nodiscard]] const TexelTile* only_tile(FragmentMask mask, std::initializer_list<const Positions*> columns, std::initializer_list<const Positions*> rows) {
        const auto first = static_cast<std::size_t>(std::countr_zero(mask));
        const auto column = (**columns.begin())[first], row = (**rows.begin())[first];
        if (column < 0 || row < 0 || spread(mask, columns, column) >= 8U || spread(mask, rows, row) >= 8U) return nullptr;
        return &find(column, row).texels;
    }
    [[nodiscard]] static std::uint32_t place(std::int32_t column, std::int32_t row) noexcept { return static_cast<std::uint32_t>((row & 7) * 8 + (column & 7)); }

private:
    // Bits qui distinguent les places du masque de `first` ; une place négative s'en distingue.
    [[nodiscard]] static std::uint32_t spread(FragmentMask mask, std::initializer_list<const Positions*> lists, std::int32_t first) noexcept {
        std::int32_t bits = 0;
        for (const auto* positions : lists)
            for (std::size_t index = 0; index < batch_size; ++index) bits |= (mask & lane_bits[index]) != 0 ? (*positions)[index] ^ first : 0;
        return static_cast<std::uint32_t>(bits);
    }
    const TextureCache::Tile& find(std::int32_t column, std::int32_t row) {
        const auto number = (static_cast<std::uint32_t>(row) / 8U) * columns_ + static_cast<std::uint32_t>(column) / 8U;
        if (tile_ != nullptr && number == number_) return *tile_;
        number_ = number;
        tile_ = &cache_.tile(address_ + number * tile_bytes(format_), format_);
        return *tile_;
    }
    static constexpr auto lane_bits = [] {
        PerFragment<FragmentMask> bits{};
        for (std::size_t index = 0; index < batch_size; ++index) bits[index] = FragmentMask{1} << index;
        return bits;
    }();

    TextureCache& cache_;
    TextureFormat format_;
    std::uint32_t address_, columns_;
    std::int32_t last_row_;
    Color border_;
    std::uint32_t number_{};
    const TextureCache::Tile* tile_{};
};

template <class Meaning>
void TextureUnit::read(TextureCache& cache, const Choice& choice, const PerFragment<float>& u, const PerFragment<float>& v, FragmentMask mask,
                       Colors& output, Meaning&& meaning) const {
    const auto& image = level(choice.level);
    // Un jeu peint ses aplats avec une image unie d'un seul pavé.
    if (image.width == 8 && image.height == 8 && wrap_s_ != Wrap::border && wrap_t_ != Wrap::border)
        if (const auto& tile = cache.tile(addresses_[choice.face] + image.address, format_); tile.uniform)
            return each_fragment(mask, [&](std::size_t index) { output[index] = meaning(index, tile.texels[0]); });
    TexelReader reader{cache, *this, image, addresses_[choice.face]};
    auto s = fixed_positions(u, image.width), t = fixed_positions(v, image.height);
    if (!choice.linear) {
        for (auto* positions : {&s, &t})
            for (auto& position : *positions) position >>= 8;
        wrap(s, image.width, wrap_s_);
        wrap(t, image.height, wrap_t_);
        reader.to_rows(t);
        if (const auto* tile = reader.only_tile(mask, {&s}, {&t}); tile != nullptr)
            each_fragment(mask, [&](std::size_t index) { output[index] = meaning(index, (*tile)[reader.place(s[index], t[index])]); });
        else
            each_fragment(mask, [&](std::size_t index) { output[index] = meaning(index, reader.at(s[index], t[index])); });
        return;
    }
    Positions next_s, next_t, part_s, part_t;
    const auto split = [](Positions& positions, Positions& next, Positions& parts) {
        for (std::size_t index = 0; index < batch_size; ++index) {
            const auto position = positions[index] - unit / 2;
            parts[index] = position & (unit - 1);
            positions[index] = position >> 8;
            next[index] = (position >> 8) + 1;
        }
    };
    split(s, next_s, part_s);
    split(t, next_t, part_t);
    wrap(s, image.width, wrap_s_);
    wrap(next_s, image.width, wrap_s_);
    wrap(t, image.height, wrap_t_);
    wrap(next_t, image.height, wrap_t_);
    reader.to_rows(t);
    reader.to_rows(next_t);
    // Les quatre voisins de chaque pixel.
    std::array<Colors, 4> corners{};
    const auto gather = [&](auto&& texel) {
        each_fragment(mask, [&](std::size_t index) {
            corners[0][index] = meaning(index, texel(s[index], t[index]));
            corners[1][index] = meaning(index, texel(next_s[index], t[index]));
            corners[2][index] = meaning(index, texel(s[index], next_t[index]));
            corners[3][index] = meaning(index, texel(next_s[index], next_t[index]));
        });
    };
    if (const auto* tile = reader.only_tile(mask, {&s, &next_s}, {&t, &next_t}); tile != nullptr)
        gather([&](std::int32_t column, std::int32_t row) { return (*tile)[reader.place(column, row)]; });
    else gather([&](std::int32_t column, std::int32_t row) { return reader.at(column, row); });
    mix(corners[0], corners[1], part_s, corners[0]);
    mix(corners[2], corners[3], part_s, corners[2]);
    mix(corners[0], corners[2], part_t, corners[0]);
    each_fragment(mask, [&](std::size_t index) { output[index] = corners[0][index]; });
}

template <class Meaning>
void TextureUnit::read_each(TextureCache& cache, const PerFragment<Choice>& choices, const PerFragment<float>& u, const PerFragment<float>& v,
                            FragmentMask mask, Colors& output, Meaning&& meaning) const {
    while (mask != 0) {
        const auto& choice = choices[static_cast<std::size_t>(std::countr_zero(mask))];
        FragmentMask alike = 0;
        for (std::size_t index = 0; index < batch_size; ++index) alike |= static_cast<FragmentMask>(choices[index] == choice) << index;
        read(cache, choice, u, v, mask & alike, output, meaning);
        mask &= ~alike;
    }
}

std::uint32_t TextureUnit::cube_face(float& u, float& v, float w) noexcept {
    const auto x = u, y = v, z = w;
    const auto width = std::fabs(x), height = std::fabs(y), depth = std::fabs(z);
    std::uint32_t face = 0;
    float across = 0.0F, up = 0.0F, axis = 0.0F;
    if (width >= height && width >= depth) {
        face = x >= 0.0F ? 0 : 1;
        across = x >= 0.0F ? -z : z;
        up = y;
        axis = width;
    } else if (height >= depth) {
        face = y >= 0.0F ? 2 : 3;
        across = x;
        up = y >= 0.0F ? -z : z;
        axis = height;
    } else {
        face = z >= 0.0F ? 4 : 5;
        across = z >= 0.0F ? x : -x;
        up = y;
        axis = depth;
    }
    u = (across / axis + 1.0F) * 0.5F;
    v = (up / axis + 1.0F) * 0.5F;
    return face;
}

void TextureUnit::sample(TextureCache& cache, const FragmentBatch& batch, const PerFragment<float>& footprint, FragmentMask mask,
                         ColorBatch& output) const {
    Colors colors{};
    if (reads_shadows()) sample_shadows(cache, batch, mask, colors);
    else {
        auto u = batch.values[coordinates_], v = batch.values[coordinates_ + 1U];
        const auto& w = batch.values[semantic::texture_0_depth];
        PerFragment<Choice> choices{};
        if (type_ == Type::cube) {
            for (auto rest = mask; rest != 0; rest &= rest - 1U) {
                const auto index = static_cast<std::size_t>(std::countr_zero(rest));
                choices[index].face = static_cast<std::uint8_t>(cube_face(u[index], v[index], w[index]));
            }
        } else if (type_ == Type::projection) {
            for (std::size_t index = 0; index < batch_size; ++index) {
                u[index] /= w[index];
                v[index] /= w[index];
            }
        }
        if (needs_footprint()) sample_levels(cache, choices, u, v, footprint, mask, colors);
        else {
            const auto same = [](std::size_t, Color texel) { return texel; };
            const Choice common{0, static_cast<std::uint8_t>(first_level_ < last_level_ ? first_level_ : 0U), magnified_};
            for (auto& choice : choices) choice = {choice.face, common.level, common.linear};
            if (type_ == Type::cube) read_each(cache, choices, u, v, mask, colors, same);
            else read(cache, common, u, v, mask, colors, same);
        }
    }
    for (std::size_t index = 0; index < batch_size; ++index) output.set(index, colors[index]);
}

// Le niveau de détail suit l'étendue de chaque pixel, et deux niveaux se mêlent au besoin.
void TextureUnit::sample_levels(TextureCache& cache, PerFragment<Choice>& choices, const PerFragment<float>& u, const PerFragment<float>& v,
                                const PerFragment<float>& footprint, FragmentMask mask, Colors& output) const {
    const auto lowest = static_cast<float>(first_level_), highest = static_cast<float>(std::max(first_level_, last_level_));
    const auto same = [](std::size_t, Color texel) { return texel; };
    PerFragment<std::int32_t> parts{};
    FragmentMask between = 0;
    for (auto rest = mask; rest != 0; rest &= rest - 1U) {
        const auto index = static_cast<std::size_t>(std::countr_zero(rest));
        const auto detail = std::log2(footprint[index]) + bias_;
        const auto bounded = std::clamp(detail == detail ? detail : 0.0F, lowest, highest);
        choices[index].linear = detail > 0.0F ? minified_ : magnified_;
        choices[index].level = static_cast<std::uint8_t>(between_levels_ ? bounded : bounded + 0.5F);
        if (!between_levels_) continue;
        parts[index] = static_cast<std::int32_t>((bounded - static_cast<float>(choices[index].level)) * static_cast<float>(unit));
        between |= static_cast<FragmentMask>(parts[index] != 0) << index;
    }
    read_each(cache, choices, u, v, mask, output, same);
    if (between == 0) return;
    for (auto& choice : choices) ++choice.level;
    auto far = output;
    read_each(cache, choices, u, v, between, far, same);
    mix(output, far, parts, output);
}

// La troisième coordonnée est la profondeur du pixel vue de la lumière ; pour un cube,
// c'est la plus grande des trois. Chaque voisin est comparé avant le mélange.
void TextureUnit::sample_shadows(TextureCache& cache, const FragmentBatch& batch, FragmentMask mask, Colors& output) const {
    auto u = batch.values[coordinates_], v = batch.values[coordinates_ + 1U];
    PerFragment<Choice> choices{};
    PerFragment<std::uint32_t> places{};
    for (auto rest = mask; rest != 0; rest &= rest - 1U) {
        const auto index = static_cast<std::size_t>(std::countr_zero(rest));
        const auto w = batch.values[semantic::texture_0_depth][index];
        auto depth = w;
        choices[index].linear = magnified_;
        if (type_ == Type::shadow_cube) {
            depth = std::max({std::fabs(u[index]), std::fabs(v[index]), std::fabs(w)});
            choices[index].face = static_cast<std::uint8_t>(cube_face(u[index], v[index], w));
        } else if (shadow_divides_) {
            u[index] /= w;
            v[index] /= w;
        }
        places[index] = ShadowTexel::depth_of(depth - shadow_bias_);
    }
    read_each(cache, choices, u, v, mask, output, [&places](std::size_t index, Color texel) {
        const auto light = ShadowTexel::of(texel).light_at(places[index]);
        return Color{light, light, light, light};
    });
}

} // namespace ravenemu::n3ds
