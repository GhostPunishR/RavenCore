#include "applets/message_box.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace ravenemu::n3ds {

namespace {

constexpr Rectangle panel{6, 6, 308, 196};
constexpr int margin = 10;

std::vector<ButtonBar::Button> buttons(std::vector<std::u16string> labels) {
    std::vector<ButtonBar::Button> buttons;
    for (auto& label : labels) buttons.push_back({std::move(label)});
    return buttons;
}

} // namespace

MessageBox::MessageBox(std::u16string text, std::vector<std::u16string> choices, std::u16string next)
    : text_(std::move(text)), choices_(buttons(std::move(choices))), next_(buttons({std::move(next)})) {
    for (const auto line : wrap_text(text_, static_cast<float>(panel.width - 2 * margin), text_size))
        line_begins_.push_back(static_cast<std::size_t>(line.data() - text_.data()));
}

std::optional<std::size_t> MessageBox::update(const AppletInput& input) {
    const auto& bar = last_page() ? choices_ : next_;
    auto choice = input.touched ? bar.at(input.x, input.y) : std::nullopt;
    if ((input.pressed & (button::a | button::start)) != 0) choice = bar.buttons().size() - 1;
    else if ((input.pressed & button::b) != 0 && bar.buttons().size() > 1) choice = 0;
    if (!choice || last_page()) return choice;
    first_line_ += lines_per_page;
    return std::nullopt;
}

void MessageBox::draw(Canvas& canvas) const {
    canvas.box({0, 0, canvas.width(), canvas.height()}, color::background);
    canvas.box(panel, color::surface, 8);
    const auto last = std::min(first_line_ + lines_per_page, line_begins_.size());
    for (auto line = first_line_; line < last; ++line) {
        const auto begin = line_begins_[line], end = line + 1 < line_begins_.size() ? line_begins_[line + 1] : text_.size();
        canvas.text(static_cast<float>(panel.x + margin), static_cast<float>(panel.y + margin) + static_cast<float>(line - first_line_) * (text_size + 1),
                    text_size, color::text, std::u16string_view{text_}.substr(begin, end - begin));
    }
    (last_page() ? choices_ : next_).draw(canvas);
}

} // namespace ravenemu::n3ds
