#include "check.hpp"
#include "font/stroke_font.hpp"
#include "ppu/raster/texture_decoder.hpp"
#include "service_client.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>

/** La police du système : celle que le programme reçoit, lue comme il la lit. */
namespace {

using namespace ravenemu::n3ds;
using namespace ravenemu::n3ds::testing;
using ravenemu::testing::check;

// Lit la police par ses renvois, comme la bibliothèque des programmes amateurs.
class FontReader {
public:
    FontReader(Client& client, std::uint32_t font) : client_(client), info_(font + 0x1c) {
        check(client.read(font) == ('C' | 'F' << 8U | 'N' << 16U | std::uint32_t{'U'} << 24U), "police en mémoire");
        images_ = client.read(info_ + 0x8);
        widths_ = client.read(info_ + 0xc);
        codes_ = client.read(info_ + 0x10);
    }

    [[nodiscard]] std::uint32_t index(char16_t code) const {
        for (auto map = codes_; map != 0; map = client_.read(map + 0x8)) {
            if (code < half(map) || code > half(map + 2)) continue;
            if (half(map + 4) == 0) return std::uint32_t{code} - half(map) + half(map + 0xc);
            for (std::uint32_t entry = 0, count = half(map + 0xc); entry < count; ++entry)
                if (half(map + 0xe + entry * 4) == code) return half(map + 0x10 + entry * 4);
        }
        return half(info_ + 2);
    }
    // Vide à gauche, largeur dessinée, largeur occupée.
    [[nodiscard]] std::array<std::uint32_t, 3> widths(std::uint32_t index) const {
        const auto place = widths_ + 8 + index * 3;
        return {byte(place), byte(place + 1), byte(place + 2)};
    }
    // Opacité d'un point de la case d'un caractère, de 0 à 255.
    [[nodiscard]] unsigned opacity(std::uint32_t index, std::uint32_t x, std::uint32_t y) const {
        const auto columns = half(images_ + 0xc), lines = half(images_ + 0xe), side = half(images_ + 0x10);
        const auto place = index % (columns * lines);
        x += place % columns * (byte(images_) + 1U) + 1U;
        y += place / columns * (byte(images_ + 1) + 1U) + 1U;
        const auto sheet = client_.read(images_ + 0x14) + index / (columns * lines) * client_.read(images_ + 4);
        std::array<std::uint8_t, 32> tile{};
        const auto begin = sheet + (y / 8 * side / 8 + x / 8) * 32;
        for (std::uint32_t offset = 0; offset < tile.size(); ++offset) tile[offset] = byte(begin + offset);
        TexelTile texels;
        decode_tile(static_cast<TextureFormat>(half(images_ + 0xa)), tile.data(), texels);
        return texels[y % 8 * 8 + x % 8].alpha;
    }

private:
    [[nodiscard]] std::uint8_t byte(std::uint32_t address) const { return client_.kernel().memory.space().read<std::uint8_t>(address); }
    [[nodiscard]] std::uint16_t half(std::uint32_t address) const { return client_.kernel().memory.space().read<std::uint16_t>(address); }

    Client& client_;
    std::uint32_t info_, images_{}, widths_{}, codes_{};
};

void shared_font_test() {
    Client client;
    const auto apt = client.open("APT:U");
    check(client.send(*apt, 0x44) == 0, "police demandée");
    const auto address = client.word(2);
    const auto block = client.object<MemoryBlock>(4);
    check(block != nullptr && address % page_size == 0, "mémoire partagée");
    auto& memory = client.kernel().memory;
    check(memory.map_block(*block, 0, Access::read) == result::success, "à sa place, sans en choisir une");
    check(memory.map_block(*block, 0, Access::read) == result::invalid_address_state, "déjà là");
    check(!memory.space().writable(address, 4), "en lecture seule");
    check(client.read(address) == 2, "annoncée prête");
    check(client.send(*apt, 0x44) == 0 && client.word(2) == address, "la même à chaque demande");

    const FontReader font(client, address + 0x80);
    const auto a = font.index(u'A'), e = font.index(u'é'), missing = font.index(u'漢');
    check(font.index(u'B') == a + 1 && e > a && missing == font.index(u'?'), "rangs des caractères");
    // Un l est un trait vertical : encre au milieu, rien autour.
    const auto l = font.index(u'l');
    const auto [left, ink, advance] = font.widths(l);
    check(left == 1 && ink == 3 && advance == 5, "largeurs du l");
    check(font.opacity(l, 1, 15) == 255 && font.opacity(l, 1, 28) == 0 && font.opacity(l, 5, 15) == 0, "dessin du l");
    // L'accent aigu est au-dessus du e, que rien d'autre ne touche.
    const auto drawn = [&font](std::uint32_t index, std::uint32_t from, std::uint32_t to) {
        unsigned total = 0;
        for (auto y = from; y < to; ++y)
            for (std::uint32_t x = 0; x < 24; ++x) total += font.opacity(index, x, y);
        return total;
    };
    check(drawn(e, 0, 10) > 1000 && drawn(font.index(u'e'), 0, 10) == 0, "accent du é");
    const auto space = font.widths(font.index(u' '));
    check(space[1] == 0 && space[2] > 4 && drawn(font.index(u' '), 0, 30) == 0, "espace vide");
    check(memory.physical().range(memory.physical_address(address), 4).size() == 4, "lisible par le processeur graphique");
}

// Chaque caractère tient dans sa case, et aucun n'est vide sauf les espaces.
void every_glyph_test() {
    const auto& font = StrokeFont::shared();
    check(font.glyphs().size() > 300, "caractères dessinés");
    char16_t last = 0;
    for (const auto& glyph : font.glyphs()) {
        const auto name = "caractère " + std::to_string(static_cast<unsigned>(glyph.code));
        check(glyph.code > last, name + " : rangé et unique");
        last = glyph.code;
        check(StrokeFont::ink_width(glyph) <= 24, name + " : pas trop large");
        check(glyph.strokes.empty() == (glyph.code == u' ' || glyph.code == u'\u00a0'), name + " : dessiné");
        for (const auto& stroke : glyph.strokes)
            for (const auto& [x, y] : {std::array{stroke.x0, stroke.y0}, std::array{stroke.x1, stroke.y1}})
                check(x > -0.01F && x < glyph.width + 0.01F && y > -5.01F && y < 23.8F, name + " : dans sa case");
    }
    check(font.find(u'漢').code == u'?', "caractère absent");
}

} // namespace

int main() {
    shared_font_test();
    every_glyph_test();
    return 0;
}
