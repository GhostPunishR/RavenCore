#include "font/stroke_font.hpp"

#include "font/glyph_paths.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace ravenemu::n3ds {

namespace {

using Stroke = StrokeFont::Stroke;
using Glyph = StrokeFont::Glyph;

// Suit un dessin de `glyph_paths` et en rend les traits.
class Pen {
public:
    explicit Pen(std::vector<Stroke>& strokes) : strokes_(strokes) {}

    void draw(std::string_view path) {
        while (!path.empty()) {
            const auto order = path.front();
            path.remove_prefix(1);
            const auto next = [&path] { return number(path); };
            switch (order) {
            case 'M': {
                const auto x = next(), y = next();
                down_ = false;
                move(x, y);
                break;
            }
            case 'L': {
                const auto x = next(), y = next();
                move(x, y);
                break;
            }
            case 'E': {
                const auto x = next(), y = next(), width = next(), height = next(), from = next(), to = next();
                arc(x, y, width, height, from, to);
                break;
            }
            case 'U': down_ = false; break;
            case 'S':
                scale_ = next();
                left_ = next();
                up_ = next();
                down_ = false;
                break;
            case 'G': {
                const auto letter = static_cast<char16_t>(path.front());
                path.remove_prefix(1);
                down_ = false;
                draw(std::ranges::find(glyph_paths, letter, &GlyphPath::code)->path);
                down_ = false;
                break;
            }
            default: break;
            }
        }
    }

    void place(float left, float up) noexcept {
        left_ = left;
        up_ = up;
        down_ = false;
    }

private:
    static float number(std::string_view& text) {
        if (text.front() == ' ') text.remove_prefix(1);
        const auto negative = text.front() == '-';
        if (negative) text.remove_prefix(1);
        float value = 0, unit = 1;
        for (bool fraction = false; !text.empty(); text.remove_prefix(1)) {
            const auto character = text.front();
            if (character == '.' && !fraction) {
                fraction = true;
            } else if (character >= '0' && character <= '9') {
                value = value * 10 + static_cast<float>(character - '0');
                if (fraction) unit *= 10;
            } else {
                break;
            }
        }
        return (negative ? -value : value) / unit;
    }

    // Va à ce point, en traçant si la plume est posée.
    void move(float x, float y) {
        x = x * scale_ + left_;
        y = y * scale_ + up_;
        if (down_) strokes_.push_back({x_, y_, x, y});
        x_ = x;
        y_ = y;
        down_ = true;
    }

    void arc(float x, float y, float width, float height, float from, float to) {
        const auto steps = std::max(2, static_cast<int>(std::lround(std::abs(to - from) / 15)));
        for (int step = 0; step <= steps; ++step) {
            const auto angle = (from + (to - from) * static_cast<float>(step) / static_cast<float>(steps)) *
                               std::numbers::pi_v<float> / 180;
            move(x + width * std::cos(angle), y + height * std::sin(angle));
        }
    }

    std::vector<Stroke>& strokes_;
    float x_{}, y_{};
    float scale_{1}, left_{}, up_{};
    bool down_{};
};

// Dessin d'un accent, autour du milieu de la lettre et à partir de son sommet.
struct AccentPath {
    std::string_view path;
    bool below{};
};

AccentPath accent_path(Accent accent) noexcept {
    switch (accent) {
    case Accent::grave: return {"M-2 3L1.2 0"};
    case Accent::acute: return {"M-1.2 0L2 3"};
    case Accent::circumflex: return {"M-3 0L0 3L3 0"};
    case Accent::caron: return {"M-3 3L0 0L3 3"};
    case Accent::tilde: return {"E-1.8 .9 1.8 1.6 180 20E1.9 2 1.8 1.6 200 340"};
    case Accent::diaeresis: return {"M-2.7 1L-2.7 1.4M2.7 1L2.7 1.4"};
    case Accent::ring: return {"E0 1.5 1.8 1.6 0 360"};
    case Accent::breve: return {"E0 2.8 2.9 2.8 190 350"};
    case Accent::dot: return {"M0 1L0 1.4"};
    case Accent::cedilla: return {"M.3 0E0 -2.7 1.6 1.7 60 -140", true};
    case Accent::ogonek: return {"M3 0E3.6 -2.2 2.2 2.2 130 290", true};
    }
    return {""};
}

float top(const Glyph& glyph) noexcept {
    float highest = 0;
    for (const auto& stroke : glyph.strokes) highest = std::max({highest, stroke.y0, stroke.y1});
    return highest;
}

// Élargit le caractère à un trait ou à un accent qui en déborde.
void fit(Glyph& glyph) noexcept {
    float left = 0, right = glyph.width;
    for (const auto& stroke : glyph.strokes) {
        left = std::min({left, stroke.x0, stroke.x1});
        right = std::max({right, stroke.x0, stroke.x1});
    }
    glyph.width = right - left;
    for (auto& stroke : glyph.strokes) {
        stroke.x0 -= left;
        stroke.x1 -= left;
    }
}

// Distance d'un point à un trait, au carré.
float distance(const Stroke& stroke, float x, float y) noexcept {
    const auto dx = stroke.x1 - stroke.x0, dy = stroke.y1 - stroke.y0;
    const auto length = dx * dx + dy * dy;
    const auto along = length == 0 ? 0 : std::clamp(((x - stroke.x0) * dx + (y - stroke.y0) * dy) / length, 0.0F, 1.0F);
    const auto away_x = x - (stroke.x0 + along * dx), away_y = y - (stroke.y0 + along * dy);
    return away_x * away_x + away_y * away_y;
}

} // namespace

const StrokeFont& StrokeFont::shared() {
    static const StrokeFont font;
    return font;
}

StrokeFont::StrokeFont() {
    for (const auto& [code, width, path] : glyph_paths) {
        glyphs_.push_back({code, width, {}});
        Pen(glyphs_.back().strokes).draw(path);
        fit(glyphs_.back());
    }
    const auto letter = [this](char16_t code) { return *std::ranges::find(glyphs_, code, &Glyph::code); };
    for (const auto& same : same_glyphs) {
        glyphs_.push_back(letter(same.letter));
        glyphs_.back().code = same.code;
    }
    for (const auto& accented : accented_glyphs) {
        auto glyph = letter(accented.letter);
        const auto [path, below] = accent_path(accented.accent);
        constexpr float gap = 2.6F;
        Pen pen(glyph.strokes);
        pen.place(glyph.width / 2, below ? 0 : top(glyph) + gap);
        pen.draw(path);
        fit(glyph);
        glyph.code = accented.code;
        glyphs_.push_back(std::move(glyph));
    }
    std::ranges::sort(glyphs_, {}, &Glyph::code);
}

const Glyph& StrokeFont::find(char16_t code) const noexcept {
    for (const auto wanted : {code, u'?'}) {
        const auto found = std::ranges::lower_bound(glyphs_, wanted, {}, &Glyph::code);
        if (found != glyphs_.end() && found->code == wanted) return *found;
    }
    return glyphs_.front();
}

float StrokeFont::coverage(const Glyph& glyph, float x, float y, float pixel) noexcept {
    x -= radius;
    y = baseline - radius - y;
    const auto reach = radius + pixel / 2;
    auto nearest = reach * reach;
    for (const auto& stroke : glyph.strokes) nearest = std::min(nearest, distance(stroke, x, y));
    return std::clamp((reach - std::sqrt(nearest)) / pixel, 0.0F, 1.0F);
}

} // namespace ravenemu::n3ds
