#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// Dessin dans l'image d'un écran, en 0x00RRVVBB : fonds, boîtes arrondies et texte.
namespace ravenemu::n3ds {

struct Rectangle {
    int x{}, y{}, width{}, height{};
    [[nodiscard]] constexpr bool contains(int px, int py) const noexcept {
        return px >= x && py >= y && px < x + width && py < y + height;
    }
};

namespace color {
inline constexpr std::uint32_t background = 0x0b0c12;
inline constexpr std::uint32_t surface = 0x191b28;
inline constexpr std::uint32_t key = 0x2a2d40;
inline constexpr std::uint32_t accent = 0xa78bfa;
inline constexpr std::uint32_t text = 0xf5f2ff;
inline constexpr std::uint32_t faint_text = 0xaaa2bc;
} // namespace color

class Canvas {
public:
    Canvas(std::span<std::uint32_t> pixels, std::uint32_t width) noexcept
        : pixels_(pixels), width_(static_cast<int>(width)), height_(static_cast<int>(pixels.size() / width)) {}

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }

    // Assombrit toute l'image de moitié.
    void darken() noexcept;
    void box(const Rectangle& place, std::uint32_t color, float corner = 0) noexcept;
    // Une ligne de texte, haute de `size` pixels et dont voici le coin supérieur gauche.
    void text(float x, float y, float size, std::uint32_t color, std::u16string_view text);
    // La même au milieu d'une boîte, réduite s'il le faut pour y tenir.
    void centered(const Rectangle& place, float size, std::uint32_t color, std::u16string_view text);

private:
    void blend(int x, int y, std::uint32_t color, float amount) noexcept;

    std::span<std::uint32_t> pixels_;
    int width_, height_;
};

[[nodiscard]] float text_width(std::u16string_view text, float size);

// Coupe un texte en lignes qui tiennent dans `width` pixels, aux espaces si possible.
// Un saut de ligne reste à la fin de la ligne qu'il termine.
[[nodiscard]] std::vector<std::u16string_view> wrap_text(std::u16string_view text, float width, float size);

} // namespace ravenemu::n3ds
