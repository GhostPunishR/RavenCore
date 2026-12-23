#include "ppu/engine2d.hpp"
#include "ppu/object_renderer.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::nds {

namespace {

constexpr std::uint16_t white = 0x7fff;
constexpr std::uint16_t transparent = 0x8000;  // bit 15 : point vide d'un calque

std::uint16_t palette_color(const Memory& memory, std::uint32_t offset) noexcept {
    return static_cast<std::uint16_t>(load(&memory.palette[offset & 0x7feU], 2) & 0x7fffU);
}

// Mosaïque horizontale (GBATEK, « LCD I/O Mosaic Function ») : chaque bloc de
// `size` points prend la couleur de son premier point.
void apply_mosaic(std::span<std::uint16_t, Engine2d::width> colors, unsigned size) noexcept {
    if (size <= 1) return;
    for (unsigned x = 0; x < Engine2d::width; ++x) colors[x] = colors[x - x % size];
}

} // namespace

std::uint32_t Engine2d::read(std::uint32_t offset) const noexcept {
    // Les défilements (0x10-0x1F) ne se relisent pas.
    if (offset >= 0x10 && offset < 0x20) return 0;
    return offset < 0x70 ? registers_[offset / 4] : 0U;
}

void Engine2d::write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask) noexcept {
    if (offset >= 0x70) return;
    auto& word = registers_[offset / 4];
    word = (word & ~mask) | (value & mask);
    // BG2X, BG2Y, BG3X, BG3Y rechargent aussitôt le point de référence.
    if (offset == 0x28 || offset == 0x2c) reload_reference(2);
    if (offset == 0x38 || offset == 0x3c) reload_reference(3);
}

// Fonds selon le mode (GBATEK, « BG Mode ») ; BG0 est le calque 3D quand
// DISPCNT bit 3 le demande, et en mode 6 (moteur A seul, comme le mode 6).
auto Engine2d::layer_kind(unsigned bg) const noexcept -> Layer {
    const auto control = display_control();
    const auto mode = control & 7U;
    switch (bg) {
    case 0:
        if (main_ && ((control & 8U) != 0 || mode == 6)) return Layer::three_d;
        return mode != 6 ? Layer::text : Layer::none;
    case 1: return mode <= 5 ? Layer::text : Layer::none;
    case 2:
        if (mode == 0 || mode == 1 || mode == 3) return Layer::text;
        if (mode == 2 || mode == 4) return Layer::affine;
        if (mode == 5) return Layer::extended;
        return mode == 6 && main_ ? Layer::large : Layer::none;
    default:
        if (mode == 0) return Layer::text;
        if (mode == 1 || mode == 2) return Layer::affine;
        return mode <= 5 ? Layer::extended : Layer::none;
    }
}

void Engine2d::render_line(unsigned line, const Vram& vram, const Memory& memory, std::span<std::uint16_t, width> out,
                           const std::uint16_t* layer3d, const std::uint8_t* alpha3d) {
    if (line == 0) {
        reload_reference(2);
        reload_reference(3);
    }
    if (line % bg_mosaic_height() == 0) {
        mosaic_x_ = reference_x_;
        mosaic_y_ = reference_y_;
    }
    compose_line(line, vram, memory, out, layer3d, alpha3d);
    advance_references();
}

void Engine2d::compose_line(unsigned line, const Vram& vram, const Memory& memory, std::span<std::uint16_t, width> out,
                            const std::uint16_t* layer3d, const std::uint8_t* alpha3d) {
    const auto control = display_control();
    const auto display_mode = (control >> 16U) & (main_ ? 3U : 1U);
    // Le moteur A compose dans tous les modes : la capture lit son image.
    if (main_ || display_mode == 1) compose_layers(line, vram, memory, graphics_, layer3d, alpha3d);
    if (display_mode == 0 || (control & 0x80U) != 0) {  // éteint ou blanc forcé
        std::fill(out.begin(), out.end(), white);
        return;
    }
    if (display_mode == 2) {  // VRAM affichée telle quelle, banque A à D
        const auto bank = (control >> 18U) & 3U;
        for (unsigned x = 0; x < width; ++x) out[x] = vram.bank_halfword(bank, (line * width + x) * 2U) & 0x7fffU;
        return;
    }
    if (display_mode == 3) {  // RAM principale : la machine prend la ligne dans la FIFO (main_memory_display.hpp)
        std::fill(out.begin(), out.end(), std::uint16_t{0});
        return;
    }
    std::copy(graphics_.begin(), graphics_.end(), out.begin());
}

void Engine2d::compose_layers(unsigned line, const Vram& vram, const Memory& memory, std::span<std::uint16_t, width> out,
                              const std::uint16_t* layer3d, const std::uint8_t* alpha3d) const {
    const auto control = display_control();
    Layers layers;
    for (unsigned bg = 0; bg < 4; ++bg) {
        const auto kind = layer_kind(bg);
        if ((control & (0x100U << bg)) == 0 || kind == Layer::none) continue;
        layers.present[bg] = true;
        if (kind == Layer::three_d) {
            layers.three_d = true;
            place_three_d(bg_offset(0, false), layer3d, alpha3d, layers);
            continue;
        }
        if (kind == Layer::text) draw_text_layer(bg, line, vram, memory, layers.colors[bg]);
        else draw_affine_layer(bg, kind, vram, memory, layers.colors[bg]);
        if ((bg_control(bg) & 0x40U) != 0) apply_mosaic(layers.colors[bg], (half(0x4c) & 15U) + 1U);
    }
    // Les objets servent aussi à la fenêtre d'objets (DISPCNT bit 15).
    ObjectLine objects;
    const auto use_objects = (control & 0x9000U) != 0;
    if (use_objects) draw_objects(main_, control, half(0x4c), line, vram, memory, objects);
    compose_pixels(line, layers, use_objects ? &objects : nullptr, palette_color(memory, main_ ? 0x000U : 0x400U), out);
}

// La ligne du rendu 3D occupe les points 0 à 255 d'un plan de 512 que BG0HOFS
// fait défiler ; le reste est vide.
void Engine2d::place_three_d(std::uint32_t scroll, const std::uint16_t* layer3d, const std::uint8_t* alpha3d, Layers& layers) noexcept {
    auto& colors = layers.colors[0];
    colors.fill(transparent);
    layers.alpha.fill(31);
    if (layer3d == nullptr) return;
    // Défilement de 0 à 255 : la fin de la ligne, à gauche ; de 257 à 511 : son
    // début, à droite.
    const auto source = scroll < width ? scroll : 0U;
    const auto target = scroll < width ? 0U : 512U - scroll;
    if (target >= width) return;
    const auto count = width - std::max(source, target);
    std::copy_n(layer3d + source, count, colors.begin() + target);
    if (alpha3d != nullptr) std::copy_n(alpha3d + source, count, layers.alpha.begin() + target);
}

auto Engine2d::background_palette(const Memory& memory, bool colors256) const noexcept -> Palette {
    Palette palette;
    const auto* const entries = &memory.palette[main_ ? 0x000U : 0x400U];
    for (unsigned index = 0; index < palette.size(); ++index)
        palette[index] = static_cast<std::uint16_t>(load(entries + index * 2U, 2) & 0x7fffU);
    for (unsigned index = 0; index < palette.size(); index += colors256 ? 256U : 16U) palette[index] = transparent;
    return palette;
}

std::uint16_t Engine2d::extended_color(const Vram& vram, unsigned slot, std::uint32_t entry) const noexcept {
    const auto area = main_ ? Vram::bg_ext_a : Vram::bg_ext_b;
    return static_cast<std::uint16_t>(vram.read(area, slot * 0x2000U + entry * 2U, 2) & 0x7fffU);
}

// GBATEK, « LCD VRAM BG Screen Data Format » : blocs de 32 × 32 entrées de
// 16 bits (tuile, retournements, palette), tuiles de 8 × 8 points. En 256
// couleurs, la palette de l'entrée choisit une palette étendue si DISPCNT
// bit 30 les active ; BG0 et BG1 peuvent prendre les emplacements 2 et 3
// (BGxCNT bit 13).
void Engine2d::draw_text_layer(unsigned bg, unsigned line, const Vram& vram, const Memory& memory,
                               std::span<std::uint16_t, width> colors) const {
    const auto control = bg_control(bg);
    const auto display = display_control();
    const auto area = main_ ? Vram::bg_a : Vram::bg_b;
    const auto area_mask = main_ ? 0x7ffffU : 0x1ffffU;
    const auto char_base = ((control >> 2U) & 15U) * 0x4000U + (main_ ? ((display >> 24U) & 7U) * 0x10000U : 0U);
    const auto screen_base = ((control >> 8U) & 31U) * 0x800U + (main_ ? ((display >> 27U) & 7U) * 0x10000U : 0U);
    const auto size = (control >> 14U) & 3U;
    const auto wide = (size & 1U) != 0;
    const auto tall = (size & 2U) != 0;
    const auto colors256 = (control & 0x80U) != 0;
    const auto extended = colors256 && (display & 0x4000'0000U) != 0;
    const auto slot = bg < 2 && (control & 0x2000U) != 0 ? bg + 2U : bg;
    const auto row = (control & 0x40U) != 0 ? line - line % bg_mosaic_height() : line;
    const auto y = (row + bg_offset(bg, true)) & (tall ? 511U : 255U);
    const auto hofs = bg_offset(bg, false);
    const auto x_mask = wide ? 511U : 255U;
    const auto map_row = screen_base + (y >> 8U) * (wide ? 0x1000U : 0x800U) + ((y & 255U) >> 3U) * 64U;
    const auto palette = background_palette(memory, colors256);
    // Une tuile entière à la fois, depuis celle que le défilement entame : son
    // entrée dans la carte, puis sa ligne (4 octets, ou 8 en 256 couleurs,
    // alignés), un quartet ou un octet par point. Une ligne de tuile nulle ne
    // donne que des points vides.
    const auto skipped = hofs & 7U;
    std::array<std::uint16_t, width + 8> points;
    for (unsigned x = 0; x < width + skipped; x += 8) {
        const auto px = (x + hofs - skipped) & x_mask;
        const auto entry = vram.read(area, (map_row + (px >> 8U) * 0x800U + ((px & 255U) >> 3U) * 2U) & area_mask, 2);
        const auto ty = (entry & 0x800U) != 0 ? 7U - (y & 7U) : y & 7U;
        const auto tile = entry & 0x3ffU;
        const auto row_address = (colors256 ? char_base + tile * 64U + ty * 8U : char_base + tile * 32U + ty * 4U) & area_mask;
        std::uint64_t tile_row = vram.read(area, row_address, 4);
        if (colors256) tile_row |= std::uint64_t{vram.read(area, row_address + 4U, 4)} << 32U;
        auto* const out = &points[x];
        if (tile_row == 0) {
            std::fill_n(out, 8, transparent);
            continue;
        }
        const auto flip = (entry & 0x400U) != 0 ? 7U : 0U;
        if (!colors256) {
            const auto* const colors16 = &palette[(entry >> 12U) * 16U];
            for (unsigned i = 0; i < 8; ++i) out[i] = colors16[(tile_row >> ((i ^ flip) * 4U)) & 15U];
        } else if (!extended) {
            for (unsigned i = 0; i < 8; ++i) out[i] = palette[(tile_row >> ((i ^ flip) * 8U)) & 0xffU];
        } else {
            for (unsigned i = 0; i < 8; ++i) {
                const auto index = static_cast<std::uint32_t>((tile_row >> ((i ^ flip) * 8U)) & 0xffU);
                out[i] = index == 0 ? transparent : extended_color(vram, slot, (entry >> 12U) * 256U + index);
            }
        }
    }
    std::copy_n(points.begin() + skipped, width, colors.begin());
}

BrightnessTable brightness_table(std::uint32_t master_brightness) noexcept {
    const auto factor = std::min<std::uint32_t>(master_brightness & 31U, 16U);
    const auto brightness_mode = (master_brightness >> 14U) & 3U;
    BrightnessTable table{};
    for (std::uint32_t five = 0; five < 32; ++five) {
        auto six = (five << 1U) | (five >> 4U);
        if (brightness_mode == 1) six += (63U - six) * factor / 16U;
        else if (brightness_mode == 2) six -= six * factor / 16U;
        table[five] = static_cast<std::uint8_t>((six << 2U) | (six >> 4U));
    }
    return table;
}

void to_argb(std::span<const std::uint16_t, Engine2d::width> colors, std::uint32_t master_brightness,
             std::span<std::uint32_t, Engine2d::width> out) noexcept {
    if ((master_brightness & 0xc000U) != 0) {
        const auto table = brightness_table(master_brightness);
        for (unsigned x = 0; x < Engine2d::width; ++x) out[x] = to_argb(colors[x], table);
        return;
    }
    // Sans luminosité maîtresse : les 5 bits de chaque composante, puis ceux
    // que leurs passages à 6 et à 8 bits répètent en bas (4, 4 et 3).
    for (unsigned x = 0; x < Engine2d::width; ++x) {
        const std::uint32_t color = colors[x];
        const auto fives = ((color & 31U) << 16U) | ((color & 0x3e0U) << 3U) | ((color >> 10U) & 31U);
        out[x] = 0xff00'0000U | (fives << 3U) | ((fives & 0x0010'1010U) >> 2U) | ((fives >> 3U) & 0x0003'0303U);
    }
}

std::uint32_t to_argb(std::uint16_t color, std::uint32_t master_brightness) noexcept {
    return to_argb(color, brightness_table(master_brightness));
}

} // namespace ravenemu::nds
