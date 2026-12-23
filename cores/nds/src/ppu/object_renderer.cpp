#include "ppu/object_renderer.hpp"

#include <algorithm>
#include <span>

namespace ravenemu::nds {

namespace {

// Largeur et hauteur en points, par forme (carré, large, haut) et taille.
constexpr std::array<std::array<std::array<unsigned, 2>, 4>, 3> object_sizes{{
    {{{8, 8}, {16, 16}, {32, 32}, {64, 64}}},
    {{{16, 8}, {32, 8}, {32, 16}, {64, 32}}},
    {{{8, 16}, {8, 32}, {16, 32}, {32, 64}}},
}};

struct Object {
    std::uint32_t attribute0;
    std::uint32_t attribute1;
    std::uint32_t attribute2;
    unsigned width;
    unsigned height;
};

class ObjectDrawer {
public:
    ObjectDrawer(bool main, std::uint32_t control, const Vram& vram, const Memory& memory) noexcept
        : main_(main), control_(control), vram_(vram), memory_(memory), oam_(main ? 0U : 0x400U) {}

    std::uint32_t oam16(unsigned offset) const noexcept { return load(&memory_.oam[oam_ + offset], 2); }

    // Couleur du point (x, y) de l'objet, ou ObjectLine::transparent.
    std::uint16_t pixel(const Object& object, unsigned x, unsigned y) const noexcept {
        if (((object.attribute0 >> 10U) & 3U) == 3) return bitmap_pixel(object, x, y);
        const auto index = texel(object, x, y);
        return index == 0 ? ObjectLine::transparent : color(object, index);
    }

    // Ligne `y` d'un objet non affine, de gauche à droite à l'écran.
    void row(const Object& object, unsigned y, std::span<std::uint16_t> out) const noexcept {
        const auto flip = (object.attribute1 & 0x1000U) != 0;
        if (((object.attribute0 >> 10U) & 3U) == 3) {
            for (unsigned x = 0; x < object.width; ++x) out[flip ? object.width - 1 - x : x] = bitmap_pixel(object, x, y);
            return;
        }
        // Une tuile à la fois : sa ligne tient en 4 octets, ou 8 en 256 couleurs, alignés.
        const auto colors256 = (object.attribute0 & 0x2000U) != 0;
        const auto tiles = object.width / 8U;
        for (unsigned tile = 0; tile < tiles; ++tile) {
            const auto address = texel_address(object, tile * 8U, y);
            std::uint64_t texels = vram_.read(area(), address & area_mask(), 4);
            if (colors256) texels |= std::uint64_t{vram_.read(area(), (address + 4U) & area_mask(), 4)} << 32U;
            const auto target = out.subspan((flip ? tiles - 1 - tile : tile) * 8U, 8);
            for (unsigned i = 0; i < 8; ++i) {
                const auto index = static_cast<unsigned>(colors256 ? (texels >> (i * 8U)) & 0xffU : (texels >> (i * 4U)) & 15U);
                target[flip ? 7U - i : i] = index == 0 ? ObjectLine::transparent : color(object, index);
            }
        }
    }

private:
    [[nodiscard]] Vram::Area area() const noexcept { return main_ ? Vram::obj_a : Vram::obj_b; }
    [[nodiscard]] std::uint32_t area_mask() const noexcept { return main_ ? 0x3ffffU : 0x1ffffU; }

    // Octet du point (x, y) d'un objet à tuiles.
    std::uint32_t texel_address(const Object& object, unsigned x, unsigned y) const noexcept {
        const auto colors256 = (object.attribute0 & 0x2000U) != 0;
        const auto tile = object.attribute2 & 0x3ffU;
        const auto tile_bytes = colors256 ? 64U : 32U;
        std::uint32_t address{};
        if ((control_ & 0x10U) != 0) {  // 1D : tuiles à la suite, pas de 32 << limite
            const auto boundary = (control_ >> 20U) & 3U;
            address = tile * (32U << boundary) + ((y / 8U) * (object.width / 8U) + x / 8U) * tile_bytes;
        } else {  // 2D : lignes de 32 tuiles de 32 octets
            address = tile * 32U + (y / 8U) * 1024U + (x / 8U) * tile_bytes;
        }
        return address + (colors256 ? (y % 8U) * 8U + x % 8U : (y % 8U) * 4U + (x % 8U) / 2U);
    }

    // Indice de couleur du point (x, y) de l'objet, 0 pour transparent.
    unsigned texel(const Object& object, unsigned x, unsigned y) const noexcept {
        const auto value = vram_.read(area(), texel_address(object, x, y) & area_mask(), 1);
        if ((object.attribute0 & 0x2000U) != 0) return value;
        return (x & 1U) != 0 ? value >> 4U : value & 15U;
    }

    std::uint16_t color(const Object& object, unsigned index) const noexcept {
        const auto colors256 = (object.attribute0 & 0x2000U) != 0;
        const auto palette = object.attribute2 >> 12U;
        if (colors256 && (control_ & 0x8000'0000U) != 0) {  // palette étendue : 16 palettes de 256 couleurs
            const auto ext = main_ ? Vram::obj_ext_a : Vram::obj_ext_b;
            return static_cast<std::uint16_t>(vram_.read(ext, (palette * 256U + index) * 2U, 2) & 0x7fffU);
        }
        const auto entry = colors256 ? index : palette * 16U + index;
        const auto base = (main_ ? 0x200U : 0x600U) + entry * 2U;
        return static_cast<std::uint16_t>(load(&memory_.palette[base & 0x7feU], 2) & 0x7fffU);
    }

    // GBATEK, « DS Video OBJs », « Bitmap OBJ Mapping » (DISPCNT bits 5, 6, 22).
    std::uint16_t bitmap_pixel(const Object& object, unsigned x, unsigned y) const noexcept {
        const auto tile = object.attribute2 & 0x3ffU;
        const auto wide = (control_ & 0x20U) != 0;
        std::uint32_t address{};
        if ((control_ & 0x40U) != 0) {  // 1D : la largeur source est celle de l'objet
            if (wide) return ObjectLine::transparent;  // combinaison réservée
            const auto boundary = main_ && (control_ & 0x40'0000U) != 0 ? 256U : 128U;
            address = tile * boundary + (y * object.width + x) * 2U;
        } else {  // 2D : bitmap source de 128 ou 256 points de large
            const auto mask_x = wide ? 0x1fU : 0x0fU;
            address = (tile & mask_x) * 0x10U + (tile & ~mask_x) * 0x80U + (y * (wide ? 256U : 128U) + x) * 2U;
        }
        const auto value = vram_.read(area(), address & area_mask(), 2);
        return (value & 0x8000U) != 0 ? static_cast<std::uint16_t>(value & 0x7fffU) : ObjectLine::transparent;
    }

    bool main_;
    std::uint32_t control_;
    const Vram& vram_;
    const Memory& memory_;
    unsigned oam_;
};

void plot(ObjectLine& out, unsigned x, std::uint16_t color, unsigned priority, unsigned mode) noexcept {
    if (mode == 2) {  // fenêtre d'objets : rien n'est dessiné
        out.window[x] = true;
        return;
    }
    // Le premier objet dessiné (plus petit numéro) garde sa place à priorité égale.
    if ((out.color[x] & ObjectLine::transparent) == 0 && out.priority[x] <= priority) return;
    out.color[x] = color;
    out.priority[x] = static_cast<std::uint8_t>(priority);
    out.priorities |= 1U << priority;
    out.semi_transparent[x] = mode == 1;
    out.any_semi_transparent |= mode == 1;
}

// Taille des blocs de mosaïque des objets, en points et en lignes.
struct Mosaic {
    unsigned width;
    unsigned height;
};

// Mosaïque (GBATEK, « LCD I/O Mosaic Function ») : la grille est celle de
// l'écran ; un bloc prend le point de l'objet sous son coin haut gauche, et
// reste vide quand ce coin tombe hors de l'objet. `row` : rangée de la boîte
// de l'objet, mosaïque comprise.
void draw_object(const ObjectDrawer& drawer, const Object& object, Mosaic mosaic, unsigned row, ObjectLine& out) {
    const auto affine = (object.attribute0 & 0x100U) != 0;
    const auto doubled = affine && (object.attribute0 & 0x200U) != 0;
    const auto mosaic_on = (object.attribute0 & 0x1000U) != 0;
    const auto box_width = object.width << (doubled ? 1U : 0U);
    const auto box_height = object.height << (doubled ? 1U : 0U);
    auto left = static_cast<int>(object.attribute1 & 0x1ffU);
    if (left >= 256) left -= 512;
    // Points de la rangée, de gauche à droite dans la boîte de l'objet.
    std::array<std::uint16_t, 128> samples;
    if (!affine) {
        drawer.row(object, (object.attribute1 & 0x2000U) != 0 ? object.height - 1 - row : row, samples);
    } else {
        // Paramètres affines PA, PB, PC, PD (8.8 signés) : attribut 3 des objets 4n à 4n+3.
        const auto group = ((object.attribute1 >> 9U) & 31U) * 32U;
        const auto parameter = [&](unsigned slot) {
            return static_cast<std::int32_t>(static_cast<std::int16_t>(drawer.oam16(group + slot * 8U + 6U)));
        };
        const auto pa = parameter(0), pb = parameter(1), pc = parameter(2), pd = parameter(3);
        const auto width = static_cast<std::int32_t>(object.width);
        const auto height = static_cast<std::int32_t>(object.height);
        const auto dy = static_cast<std::int32_t>(row) - static_cast<std::int32_t>(box_height / 2);
        for (unsigned column = 0; column < box_width; ++column) {
            const auto dx = static_cast<std::int32_t>(column) - static_cast<std::int32_t>(box_width / 2);
            const auto tx = ((pa * dx + pb * dy) >> 8) + width / 2;
            const auto ty = ((pc * dx + pd * dy) >> 8) + height / 2;
            const auto inside = tx >= 0 && ty >= 0 && tx < width && ty < height;
            samples[column] = inside ? drawer.pixel(object, static_cast<unsigned>(tx), static_cast<unsigned>(ty))
                                     : ObjectLine::transparent;
        }
    }
    const auto priority = (object.attribute2 >> 10U) & 3U;
    const auto mode = (object.attribute0 >> 10U) & 3U;
    const auto end = std::min(256, left + static_cast<int>(box_width));
    for (auto x = std::max(0, left); x < end; ++x) {
        auto source = x - left;
        if (mosaic_on) source = x - x % static_cast<int>(mosaic.width) - left;
        if (source < 0) continue;
        const auto color = samples[static_cast<std::size_t>(source)];
        if (color != ObjectLine::transparent) plot(out, static_cast<unsigned>(x), color, priority, mode);
    }
}

} // namespace

void draw_objects(bool main, std::uint32_t display_control, std::uint32_t mosaic, unsigned line, const Vram& vram,
                  const Memory& memory, ObjectLine& out) {
    std::fill(out.color.begin(), out.color.end(), ObjectLine::transparent);
    std::fill(out.priority.begin(), out.priority.end(), std::uint8_t{4});
    out.semi_transparent.fill(false);
    out.window.fill(false);
    out.priorities = 0;
    out.any_semi_transparent = false;
    const ObjectDrawer drawer{main, display_control, vram, memory};
    const Mosaic blocks{((mosaic >> 8U) & 15U) + 1U, ((mosaic >> 12U) & 15U) + 1U};
    const auto mosaic_line = line - line % blocks.height;
    for (unsigned index = 0; index < 128; ++index) {
        const auto attribute0 = drawer.oam16(index * 8U);
        if ((attribute0 & 0x300U) == 0x200U) continue;  // objet masqué
        const auto shape = attribute0 >> 14U;
        if (shape == 3) continue;  // forme interdite
        const auto attribute1 = drawer.oam16(index * 8U + 2U);
        const auto size = object_sizes[shape][attribute1 >> 14U];
        // Les objets que la ligne ne coupe pas, presque tous, s'arrêtent ici.
        const auto box_height = size[1] << ((attribute0 & 0x300U) == 0x300U ? 1U : 0U);
        const auto row = (((attribute0 & 0x1000U) != 0 ? mosaic_line : line) - (attribute0 & 0xffU)) & 0xffU;
        if (row >= box_height) continue;
        draw_object(drawer, {attribute0, attribute1, drawer.oam16(index * 8U + 4U), size[0], size[1]}, blocks, row, out);
    }
}

} // namespace ravenemu::nds
