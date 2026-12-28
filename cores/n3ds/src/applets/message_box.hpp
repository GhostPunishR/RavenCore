#pragma once

#include "applets/applet_input.hpp"
#include "applets/button_bar.hpp"
#include "applets/canvas.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

// Un texte et des boutons sur l'écran tactile, page après page s'il est long.
namespace ravenemu::n3ds {

class MessageBox {
public:
    // `next` nomme le bouton qui passe à la page suivante.
    MessageBox(std::u16string text, std::vector<std::u16string> choices, std::u16string next);

    // Rang du choix fait. A et Start prennent le dernier, B le premier s'il y en a deux.
    std::optional<std::size_t> update(const AppletInput& input);
    void draw(Canvas& canvas) const;
    [[nodiscard]] const std::u16string& text() const noexcept { return text_; }

    // Relu dans une boîte faite du même texte.
    template <class Archive>
    void serialize(Archive& archive) {
        auto line = static_cast<std::uint32_t>(first_line_);
        archive(line);
        archive.require(line % lines_per_page == 0 && (line == 0 || line < line_begins_.size()));
        first_line_ = line;
    }

private:
    static constexpr float text_size = 17;
    static constexpr std::size_t lines_per_page = 10;

    [[nodiscard]] bool last_page() const noexcept { return first_line_ + lines_per_page >= line_begins_.size(); }

    std::u16string text_;
    std::vector<std::size_t> line_begins_;  // dans le texte
    ButtonBar choices_, next_;
    std::size_t first_line_{};
};

} // namespace ravenemu::n3ds
