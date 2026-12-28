#pragma once

#include "applets/canvas.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Un à trois boutons en bas de l'écran tactile, de gauche à droite.
namespace ravenemu::n3ds {

class ButtonBar {
public:
    struct Button {
        std::u16string label;
        bool enabled{true};
    };

    ButtonBar() = default;
    explicit ButtonBar(std::vector<Button> buttons) : buttons_(std::move(buttons)) {}

    [[nodiscard]] std::vector<Button>& buttons() noexcept { return buttons_; }
    [[nodiscard]] const std::vector<Button>& buttons() const noexcept { return buttons_; }
    [[nodiscard]] Rectangle place(std::size_t index) const noexcept {
        constexpr int left = 6, right = 314, gap = 6;
        const auto count = static_cast<int>(buttons_.size());
        const auto width = (right - left - gap * (count - 1)) / count;
        return {left + static_cast<int>(index) * (width + gap), 208, width, 27};
    }
    // Bouton actif à cet endroit.
    [[nodiscard]] std::optional<std::size_t> at(int x, int y) const noexcept {
        for (std::size_t index = 0; index < buttons_.size(); ++index)
            if (buttons_[index].enabled && place(index).contains(x, y)) return index;
        return std::nullopt;
    }
    // Le dernier bouton, celui qui valide, est mis en avant.
    void draw(Canvas& canvas) const {
        for (std::size_t index = 0; index < buttons_.size(); ++index) {
            const auto& [label, enabled] = buttons_[index];
            const auto main = enabled && index + 1 == buttons_.size();
            canvas.box(place(index), main ? color::accent : color::key, 6);
            canvas.centered(place(index), 19, main ? color::background : enabled ? color::text : color::faint_text, label);
        }
    }

private:
    std::vector<Button> buttons_;
};

} // namespace ravenemu::n3ds
