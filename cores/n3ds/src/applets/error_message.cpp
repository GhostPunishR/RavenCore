#include "applets/error_message.hpp"

#include "applets/applet_words.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

namespace ravenemu::n3ds {

namespace {

namespace field {
constexpr std::size_t type = 0x0, code = 0x4, text = 0xc, text_room = 1900, result = 0xee7;
} // namespace field

constexpr std::uint8_t code_type = 0, text_type = 1;  // l'octet suivant porte des options
constexpr std::uint8_t closed = 1;

} // namespace

ErrorMessage::ErrorMessage(Bytes configuration, Language language) : state_(std::move(configuration)) {
    const auto words = applet_words(language);
    std::u16string text;
    switch (state_.get<std::uint8_t>(field::type)) {
    case code_type: {
        const auto code = state_.get<std::uint32_t>(field::code);
        std::array<char, 16> number{};
        std::snprintf(number.data(), number.size(), "%03u-%04u", static_cast<unsigned>(code / 10000), static_cast<unsigned>(code % 10000));
        text = words.error_code;
        for (const auto* digit = number.data(); *digit != 0; ++digit) text += static_cast<char16_t>(*digit);
        break;
    }
    case text_type: text = state_.text(field::text, field::text_room); break;
    default: return;
    }
    box_.emplace(std::move(text), std::vector{std::u16string{words.confirm}}, std::u16string{words.next});
}

void ErrorMessage::update(const AppletInput& input) {
    if (box_ && box_->update(input)) box_.reset();
}

void ErrorMessage::draw(Screen screen, Canvas& canvas) const {
    if (screen == Screen::top) canvas.darken();
    else if (box_) box_->draw(canvas);
}

SystemApplet::Bytes ErrorMessage::result() {
    state_.set(field::result, closed);
    return state_.bytes();
}

} // namespace ravenemu::n3ds
