#pragma once

#include <vector>

// La police de RavenCore : des caractères faits de traits, rendus à n'importe quelle
// taille avec des bords lissés. Elle sert aux écrans que le cœur dessine lui-même et
// à la police que le système prête aux programmes.
namespace ravenemu::n3ds {

class StrokeFont {
public:
    // Un trait droit ; x part du bord gauche, y du pied des lettres et monte.
    struct Stroke {
        float x0, y0, x1, y1;
    };
    struct Glyph {
        char16_t code;
        float width;  // du premier au dernier trait, sans leur épaisseur
        std::vector<Stroke> strokes;
    };

    static constexpr float radius = 1.2F;       // demi-épaisseur des traits
    static constexpr float line_height = 30;    // d'une ligne à la suivante
    static constexpr float baseline = 25;       // du haut de la ligne au pied des lettres
    static constexpr float side = 1;            // vide laissé de chaque côté

    // La même pour tous, préparée au premier appel.
    [[nodiscard]] static const StrokeFont& shared();

    [[nodiscard]] const std::vector<Glyph>& glyphs() const noexcept { return glyphs_; }  // par code croissant
    // Le caractère, ou « ? » s'il n'est pas dessiné.
    [[nodiscard]] const Glyph& find(char16_t code) const noexcept;
    [[nodiscard]] static float ink_width(const Glyph& glyph) noexcept { return glyph.width + 2 * radius; }
    [[nodiscard]] static float advance(const Glyph& glyph) noexcept { return ink_width(glyph) + 2 * side; }

    // Part de l'encre, de 0 à 1, dans un pixel dont voici le centre : x depuis le bord
    // gauche de l'encre, y depuis le haut de la ligne. `pixel` est sa taille.
    [[nodiscard]] static float coverage(const Glyph& glyph, float x, float y, float pixel) noexcept;

private:
    StrokeFont();

    std::vector<Glyph> glyphs_;
};

} // namespace ravenemu::n3ds
