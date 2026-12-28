#include "applets/canvas.hpp"

#include "font/stroke_font.hpp"

#include <algorithm>
#include <cmath>

namespace ravenemu::n3ds {

namespace {

float advance(char16_t code, float size) {
    return code == u'\n' ? 0 : StrokeFont::advance(StrokeFont::shared().find(code)) * size / StrokeFont::line_height;
}

} // namespace

void Canvas::darken() noexcept {
    for (auto& pixel : pixels_) pixel = pixel >> 1U & 0x7f'7f7fU;
}

void Canvas::blend(int x, int y, std::uint32_t color, float amount) noexcept {
    if (x < 0 || y < 0 || x >= width_ || y >= height_ || amount <= 0) return;
    auto& pixel = pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
    const auto part = static_cast<std::uint32_t>(std::lround(amount * 256));
    std::uint32_t mixed = 0;
    for (const auto shift : {0U, 8U, 16U})
        mixed |= ((color >> shift & 0xffU) * part + (pixel >> shift & 0xffU) * (256 - part)) >> 8U << shift;
    pixel = mixed;
}

void Canvas::box(const Rectangle& place, std::uint32_t color, float corner) noexcept {
    const auto half_width = static_cast<float>(place.width) / 2, half_height = static_cast<float>(place.height) / 2;
    for (int y = 0; y < place.height; ++y)
        for (int x = 0; x < place.width; ++x) {
            // Distance au coin arrondi, nulle loin des coins.
            const auto dx = std::max(std::abs(static_cast<float>(x) + 0.5F - half_width) - (half_width - corner), 0.0F);
            const auto dy = std::max(std::abs(static_cast<float>(y) + 0.5F - half_height) - (half_height - corner), 0.0F);
            blend(place.x + x, place.y + y, color, corner == 0 ? 1 : std::clamp(corner + 0.5F - std::hypot(dx, dy), 0.0F, 1.0F));
        }
}

void Canvas::text(float x, float y, float size, std::uint32_t color, std::u16string_view text) {
    const auto scale = size / StrokeFont::line_height;
    for (const auto code : text) {
        const auto& glyph = StrokeFont::shared().find(code);
        const auto left = x + StrokeFont::side * scale;
        const auto first = static_cast<int>(std::floor(left)), last = static_cast<int>(std::ceil(left + StrokeFont::ink_width(glyph) * scale));
        const auto top = static_cast<int>(std::floor(y)), bottom = static_cast<int>(std::ceil(y + size));
        if (!glyph.strokes.empty() && code != u'\n')
            for (int row = top; row < bottom; ++row)
                for (int column = first; column < last; ++column)
                    blend(column, row, color,
                          StrokeFont::coverage(glyph, (static_cast<float>(column) + 0.5F - left) / scale,
                                               (static_cast<float>(row) + 0.5F - y) / scale, 1 / scale));
        x += advance(code, size);
    }
}

void Canvas::centered(const Rectangle& place, float size, std::uint32_t color, std::u16string_view text) {
    const auto room = static_cast<float>(place.width) - 4;
    if (const auto wanted = text_width(text, size); wanted > room) size *= room / wanted;
    this->text(static_cast<float>(place.x) + (static_cast<float>(place.width) - text_width(text, size)) / 2,
               static_cast<float>(place.y) + (static_cast<float>(place.height) - size) / 2, size, color, text);
}

float text_width(std::u16string_view text, float size) {
    float width = 0;
    for (const auto code : text) width += advance(code, size);
    return width;
}

std::vector<std::u16string_view> wrap_text(std::u16string_view text, float width, float size) {
    std::vector<std::u16string_view> lines;
    std::size_t begin = 0, space = 0;  // début de la ligne, et suite de son dernier espace
    float used = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        const auto wide = advance(text[index], size);
        if (used + wide > width && index > begin && text[index] != u' ') {
            const auto cut = space > begin ? space : index;
            lines.push_back(text.substr(begin, cut - begin));
            begin = cut;
            used = text_width(text.substr(begin, index - begin), size);
        }
        used += wide;
        if (text[index] == u' ') space = index + 1;
        if (text[index] == u'\n') {
            lines.push_back(text.substr(begin, index + 1 - begin));
            begin = space = index + 1;
            used = 0;
        }
    }
    lines.push_back(text.substr(begin));
    return lines;
}

} // namespace ravenemu::n3ds
