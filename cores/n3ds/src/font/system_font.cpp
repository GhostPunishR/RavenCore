#include "font/system_font.hpp"

#include "font/stroke_font.hpp"
#include "ppu/tiling.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>
#include <utility>

namespace ravenemu::n3ds {

namespace {

constexpr std::uint32_t header_size = 0x80;
constexpr std::uint32_t cell_width = 24;
constexpr auto cell_height = static_cast<std::uint32_t>(StrokeFont::line_height);
constexpr std::uint32_t columns = 10;
constexpr std::uint32_t lines = 8;
constexpr std::uint32_t sheet_side = 256;
constexpr std::uint32_t sheet_size = sheet_side * sheet_side / 2;
constexpr std::uint32_t alpha_4_bits = 11;  // format de texture
static_assert(columns * (cell_width + 1) < sheet_side && lines * (cell_height + 1) < sheet_side);

// Écrit des champs à la suite, puis revient compléter les renvois.
class Writer {
public:
    void name(std::string_view text) { bytes_.insert(bytes_.end(), text.begin(), text.end()); }
    template <class T>
    std::size_t put(T value) {
        const auto place = bytes_.size();
        bytes_.resize(place + sizeof(T));
        set(place, value);
        return place;
    }
    template <class T>
    void set(std::size_t place, T value) { std::memcpy(bytes_.data() + place, &value, sizeof(T)); }
    void align(std::size_t unit) { bytes_.resize((bytes_.size() + unit - 1) / unit * unit); }
    // Commence une partie du fichier ; `end` en écrit la taille.
    std::size_t begin(std::string_view text) {
        align(4);
        name(text);
        return put<std::uint32_t>(0);
    }
    void end(std::size_t place) {
        align(4);
        set(place, static_cast<std::uint32_t>(bytes_.size() - place + 4));
    }
    // Un renvoi, que `link` fait viser la suite du fichier.
    std::size_t put_link() {
        const auto place = put<std::uint32_t>(0);
        links_.push_back(static_cast<std::uint32_t>(place));
        return place;
    }
    void link(std::size_t place) { set(place, size()); }
    [[nodiscard]] std::uint32_t size() const noexcept { return static_cast<std::uint32_t>(bytes_.size()); }
    [[nodiscard]] std::vector<std::uint8_t>& bytes() noexcept { return bytes_; }
    [[nodiscard]] std::vector<std::uint32_t>& links() noexcept { return links_; }

private:
    std::vector<std::uint8_t> bytes_;
    std::vector<std::uint32_t> links_;
};

std::uint8_t ink_width(const StrokeFont::Glyph& glyph) noexcept {
    return static_cast<std::uint8_t>(std::min(cell_width, static_cast<std::uint32_t>(std::ceil(StrokeFont::ink_width(glyph)))));
}

void put_widths(Writer& file, const StrokeFont::Glyph& glyph) {
    const auto ink = glyph.strokes.empty() ? std::uint8_t{0} : ink_width(glyph);
    file.put(static_cast<std::uint8_t>(StrokeFont::side));
    file.put(ink);
    file.put(static_cast<std::uint8_t>(ink_width(glyph) + 2 * static_cast<int>(StrokeFont::side)));
}

// Dessine un caractère dans sa case, en opacités de 4 bits.
void draw(const StrokeFont::Glyph& glyph, std::uint32_t index, std::uint8_t* sheets) {
    const auto place = index % (columns * lines);
    auto* sheet = sheets + index / (columns * lines) * sheet_size;
    const auto left = place % columns * (cell_width + 1) + 1, up = place / columns * (cell_height + 1) + 1;
    constexpr TiledLayout layout{sheet_side};
    for (std::uint32_t y = 0; y < cell_height; ++y)
        for (std::uint32_t x = 0; x < ink_width(glyph); ++x) {
            const auto ink = StrokeFont::coverage(glyph, static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F, 1);
            const auto texel = layout.index(left + x, up + y);
            sheet[texel / 2] = static_cast<std::uint8_t>(sheet[texel / 2] | std::lround(ink * 15) << texel % 2 * 4);
        }
}

void put_images(Writer& file, std::size_t link, const std::vector<StrokeFont::Glyph>& glyphs) {
    const auto sheets = (glyphs.size() + columns * lines - 1) / (columns * lines);
    const auto images = file.begin("TGLP");
    file.link(link);
    file.put(static_cast<std::uint8_t>(cell_width));
    file.put(static_cast<std::uint8_t>(cell_height));
    file.put(static_cast<std::uint8_t>(StrokeFont::baseline));
    file.put(static_cast<std::uint8_t>(cell_width));
    file.put(sheet_size);
    file.put(static_cast<std::uint16_t>(sheets));
    file.put(static_cast<std::uint16_t>(alpha_4_bits));
    file.put(static_cast<std::uint16_t>(columns));
    file.put(static_cast<std::uint16_t>(lines));
    file.put(static_cast<std::uint16_t>(sheet_side));
    file.put(static_cast<std::uint16_t>(sheet_side));
    const auto pixels = file.put_link();
    file.align(0x80);  // le processeur graphique lit les images ici même
    file.link(pixels);
    const auto begin = file.size();
    file.bytes().resize(begin + sheets * sheet_size);
    for (std::uint32_t index = 0; index < glyphs.size(); ++index) draw(glyphs[index], index, file.bytes().data() + begin);
    file.end(images);
}

struct CodesPart {
    std::size_t begin;
    std::size_t next;
};

// Commence une correspondance entre des codes et les rangs des caractères ; rend le
// renvoi vers la suivante.
CodesPart put_codes(Writer& file, std::size_t link, char16_t first, char16_t last, std::uint16_t method) {
    const auto part = file.begin("CMAP");
    file.link(link);
    file.put<std::uint16_t>(first);
    file.put<std::uint16_t>(last);
    file.put(method);
    file.put<std::uint16_t>(0);
    return {part, file.put_link()};
}

} // namespace

const SystemFont& SystemFont::shared() {
    static const SystemFont font;
    return font;
}

void SystemFont::write(std::span<std::uint8_t> memory, std::uint32_t address) const {
    std::ranges::copy(bytes_, memory.begin());
    for (const auto place : links_) {
        std::uint32_t target;
        std::memcpy(&target, bytes_.data() + place, sizeof target);
        if (target == 0) continue;  // renvoi vers rien : fin d'une liste
        target += address;
        std::memcpy(memory.data() + place, &target, sizeof target);
    }
}

SystemFont::SystemFont() {
    const auto& font = StrokeFont::shared();
    const auto& glyphs = font.glyphs();
    const auto rank = [&](char16_t code) { return static_cast<std::uint16_t>(&font.find(code) - glyphs.data()); };
    Writer file;
    // Le premier mot dit où en est le chargement : un jeu attend 2, « prête ».
    file.put<std::uint32_t>(2);
    file.bytes().resize(header_size);

    file.name("CFNU");
    file.put<std::uint16_t>(0xfeff);
    file.put<std::uint16_t>(0x14);
    file.put<std::uint32_t>(0x0300'0000);
    const auto file_size = file.put<std::uint32_t>(0);
    file.put<std::uint32_t>(5);  // parties

    const auto info = file.begin("FINF");
    file.put<std::uint8_t>(1);  // caractères en images
    file.put(static_cast<std::uint8_t>(StrokeFont::line_height));
    file.put(rank(u'?'));  // à la place d'un caractère absent
    put_widths(file, font.find(u'?'));
    file.put<std::uint8_t>(1);  // Unicode
    const auto to_images = file.put_link(), to_widths = file.put_link(), to_codes = file.put_link();
    file.put(static_cast<std::uint8_t>(cell_height));
    file.put(static_cast<std::uint8_t>(cell_width));
    file.put(static_cast<std::uint8_t>(StrokeFont::baseline));
    file.put<std::uint8_t>(0);
    file.end(info);

    put_images(file, to_images, glyphs);

    const auto widths = file.begin("CWDH");
    file.link(to_widths);
    file.put<std::uint16_t>(0);
    file.put(static_cast<std::uint16_t>(glyphs.size() - 1));
    file.put_link();
    for (const auto& glyph : glyphs) put_widths(file, glyph);
    file.end(widths);

    // Les codes ASCII se suivent ; les autres sont cherchés un à un.
    const auto ascii = put_codes(file, to_codes, u' ', u'~', 0);
    file.put(rank(u' '));
    file.end(ascii.begin);
    const auto first = std::size_t{rank(u'~')} + 1;
    const auto others = put_codes(file, ascii.next, glyphs[first].code, glyphs.back().code, 2);
    file.put(static_cast<std::uint16_t>(glyphs.size() - first));
    for (auto index = first; index < glyphs.size(); ++index) {
        file.put<std::uint16_t>(glyphs[index].code);
        file.put(static_cast<std::uint16_t>(index));
    }
    file.end(others.begin);
    file.set(file_size, file.size() - header_size);
    bytes_ = std::move(file.bytes());
    links_ = std::move(file.links());
}

} // namespace ravenemu::n3ds
