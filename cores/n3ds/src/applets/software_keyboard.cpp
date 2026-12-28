#include "applets/software_keyboard.hpp"

#include "applets/applet_words.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>

namespace ravenemu::n3ds {

namespace {

// Places des champs dans SwkbdState.
namespace field {
constexpr std::size_t type = 0x0, last_button = 0x4, rule = 0x8, password = 0xc, parental = 0x10, darken = 0x14;
constexpr std::size_t filters = 0x18, longest = 0x20, digits_allowed = 0x24, button_text = 0x26, button_text_room = 17;
constexpr std::size_t left_of_zero = 0x8c, right_of_zero = 0x8e, hint = 0x90, hint_room = 65;
constexpr std::size_t several_lines = 0x113, qwerty = 0x119, button_submits = 0x11a, initial_text = 0x120;
constexpr std::size_t result = 0x138, text_place = 0x144, text_length = 0x148;
constexpr std::size_t answer = 0x14c, answer_text = 0x150;
} // namespace field

namespace filter {
constexpr std::uint32_t digits = 1U << 0U, at = 1U << 1U, percent = 1U << 2U, backslash = 1U << 3U, ask_program = 1U << 5U;
} // namespace filter

enum Type : std::uint32_t { normal, qwerty, number_pad, western, type_count };
enum Rule : std::uint32_t { anything, not_empty, not_empty_nor_blank, not_blank, fixed_length };
enum Answer : std::int32_t { accepted, close, retry };

constexpr std::int32_t invalid_input = -2, parental_accepted = 20, banned_input = 30;
constexpr std::array<std::int32_t, 3> first_result{0, 1, 3};  // selon le nombre de boutons

constexpr unsigned hiding_delay = 60;
constexpr float text_size = 17;
constexpr Rectangle text_field{5, 4, 310, 56};
constexpr char16_t bullet = u'•';

constexpr bool is_digit(char16_t code) noexcept { return code >= u'0' && code <= u'9'; }
constexpr bool is_blank(char16_t code) noexcept { return code == u' ' || code == u'\n' || code == u'\u3000' || code == u'\u00a0'; }

} // namespace

SoftwareKeyboard::SoftwareKeyboard(Bytes configuration, SharedBlock shared, Language language)
    : state_(std::move(configuration)), shared_(std::move(shared)), confirm_label_(applet_words(language).confirm) {
    longest_ = state_.get<std::uint16_t>(field::longest);
    const auto text_bytes = static_cast<std::uint32_t>(longest_ + 1) * 2;
    if (state_.get<std::uint32_t>(field::type) >= type_count || state_.get<std::uint32_t>(field::last_button) > 2 || longest_ == 0 ||
        !shared_.contains(0, text_bytes)) {
        finish(invalid_input, false);
        return;
    }
    read_configuration(language);

    if (const auto place = state_.get<std::int32_t>(field::initial_text);
        place >= 0 && shared_.contains(static_cast<std::uint32_t>(place), text_bytes)) {
        Bytes bytes(text_bytes);
        shared_.read(static_cast<std::uint32_t>(place), bytes);
        text_ = Record{std::move(bytes)}.text(0, longest_);
        cursor_ = text_.size();
    }
    since_typed_ = hiding_delay;
}

void SoftwareKeyboard::read_configuration(Language language) {
    filters_ = state_.get<std::uint32_t>(field::filters);
    rule_ = state_.get<std::uint32_t>(field::rule);
    digits_allowed_ = state_.get<std::uint16_t>(field::digits_allowed);
    password_ = static_cast<Password>(std::min(state_.get<std::uint32_t>(field::password), 2U));
    darken_ = state_.get<std::uint32_t>(field::darken) != 0;
    hint_ = state_.text(field::hint, field::hint_room);

    const auto type = state_.get<std::uint32_t>(field::type);
    options_.letters_only = type == qwerty;
    options_.azerty = language == Language::french && type != qwerty && state_.get<std::uint8_t>(field::qwerty) == 0;
    options_.several_lines = state_.get<std::uint8_t>(field::several_lines) != 0;
    options_.left_of_zero = state_.get<char16_t>(field::left_of_zero);
    options_.right_of_zero = state_.get<char16_t>(field::right_of_zero);
    const auto parental = state_.get<std::uint32_t>(field::parental) != 0;
    show_page(type == number_pad || parental ? KeyboardPage::digits : KeyboardPage::letters, false);

    const auto words = applet_words(language);
    constexpr std::array<std::array<Slot, 3>, 3> layouts{{{Slot::right}, {Slot::left, Slot::right}, {Slot::left, Slot::middle, Slot::right}}};
    const auto last = state_.get<std::uint32_t>(field::last_button);
    for (std::uint32_t index = 0; index <= last; ++index) {
        const auto slot = layouts[last][index];
        const auto number = static_cast<std::size_t>(slot);
        auto label = state_.text(field::button_text + number * field::button_text_room * 2, field::button_text_room);
        if (label.empty()) label = std::array{words.cancel, words.forgotten, words.confirm}[number];
        bar_.buttons().push_back({std::move(label)});
        slots_.push_back(slot);
    }
}

void SoftwareKeyboard::show_page(KeyboardPage page, bool shifted) {
    // La touche choisie garde son rang, d'une page à l'autre comme en majuscules.
    const auto buttons_from = keys_.size();
    page_ = page;
    shifted_ = shifted;
    keys_ = keyboard_keys(page, shifted, options_);
    if (focus_ && *focus_ >= buttons_from) focus_ = *focus_ - buttons_from + keys_.size();
}

bool SoftwareKeyboard::accepts(char16_t code) const noexcept {
    if (text_.size() >= longest_) return false;
    if ((filters_ & filter::at) != 0 && code == u'@') return false;
    if ((filters_ & filter::percent) != 0 && code == u'%') return false;
    if ((filters_ & filter::backslash) != 0 && code == u'\\') return false;
    return (filters_ & filter::digits) == 0 || !is_digit(code) ||
           static_cast<std::size_t>(std::ranges::count_if(text_, is_digit)) < digits_allowed_;
}

bool SoftwareKeyboard::valid() const noexcept {
    const auto blank = !text_.empty() && std::ranges::all_of(text_, is_blank);
    switch (rule_) {
    case not_empty: return !text_.empty();
    case not_empty_nor_blank: return !text_.empty() && !blank;
    case not_blank: return !blank;
    case fixed_length: return text_.size() == longest_;
    default: return true;
    }
}

void SoftwareKeyboard::insert(char16_t code) {
    if (!accepts(code)) return;
    text_.insert(cursor_++, 1, code);
    since_typed_ = 0;
    if (shifted_) show_page(page_, false);
}

void SoftwareKeyboard::erase() {
    if (cursor_ == 0) return;
    text_.erase(--cursor_, 1);
    since_typed_ = hiding_delay;
}

void SoftwareKeyboard::press(const Key& key) {
    switch (key.action) {
    case Key::Action::type: return insert(key.code);
    case Key::Action::erase: return erase();
    case Key::Action::shift: return show_page(page_, !shifted_);
    case Key::Action::change_page: return show_page(key.page, false);
    }
}

void SoftwareKeyboard::press_button(std::size_t index) {
    const auto submits = state_.get<std::uint8_t>(field::button_submits + static_cast<std::size_t>(slots_[index])) != 0;
    if (submits && !valid()) return;
    chosen_ = index;
    if (submits && (filters_ & filter::ask_program) != 0) {
        finish(0, true);
        stage_ = Stage::question;
        return;
    }
    const auto parental = state_.get<std::uint32_t>(field::parental) != 0;
    finish(parental && submits ? parental_accepted : first_result[slots_.size() - 1] + static_cast<std::int32_t>(index), submits);
}

// Rend le texte dans la mémoire partagée, avec un zéro final.
void SoftwareKeyboard::finish(std::int32_t result, bool keep_text) {
    stage_ = Stage::finished;
    state_.set(field::result, result);
    state_.set(field::text_place, std::int32_t{0});
    const auto length = keep_text ? text_.size() : 0;
    state_.set(field::text_length, static_cast<std::uint16_t>(length));
    if (!shared_.contains(0, static_cast<std::uint32_t>(length + 1) * 2)) return;
    Record text{Bytes((length + 1) * 2)};
    text.set_text(0, length, text_);
    shared_.write(0, text.bytes());
}

std::optional<SystemApplet::Bytes> SoftwareKeyboard::take_question() {
    if (stage_ != Stage::question) return std::nullopt;
    stage_ = Stage::waiting;
    return state_.bytes();
}

void SoftwareKeyboard::answer(std::span<const std::uint8_t> bytes) {
    if (stage_ != Stage::waiting) return;
    const Record reply{{bytes.begin(), bytes.end()}};
    const auto verdict = reply.get<std::int32_t>(field::answer);
    state_.set(field::answer, verdict);
    if (verdict == accepted) return finish(first_result[slots_.size() - 1] + static_cast<std::int32_t>(chosen_), true);
    refuse(reply.text(field::answer_text, longest_refusal));
}

void SoftwareKeyboard::refuse(std::u16string text) {
    refusal_.emplace(std::move(text), std::vector{confirm_label_}, confirm_label_);
    stage_ = Stage::refused;
}

void SoftwareKeyboard::update(const AppletInput& input) {
    if (stage_ == Stage::refused) {
        if (!refusal_->update(input)) return;
        refusal_.reset();
        stage_ = Stage::typing;
        if (state_.get<std::int32_t>(field::answer) == close) finish(banned_input, true);
        return;
    }
    if (stage_ != Stage::typing) return;
    since_typed_ = std::min(since_typed_ + 1, hiding_delay);

    const auto pressed = [&input](std::uint32_t wanted) { return (input.pressed & wanted) != 0; };
    if (pressed(button::left | button::right | button::up | button::down))
        move_focus(pressed(button::right) - pressed(button::left), pressed(button::down) - pressed(button::up));
    if (pressed(button::l) && cursor_ > 0) --cursor_;
    if (pressed(button::r) && cursor_ < text_.size()) ++cursor_;
    if (pressed(button::b)) erase();
    if (pressed(button::x) && page_ != KeyboardPage::digits) show_page(page_, !shifted_);
    if (pressed(button::y) && page_ != KeyboardPage::digits) insert(u' ');
    if (pressed(button::select) && page_ != KeyboardPage::digits && !options_.letters_only)
        show_page(static_cast<KeyboardPage>((static_cast<unsigned>(page_) + 1) % 3), false);
    if (pressed(button::start)) return press_button(slots_.size() - 1);
    if (pressed(button::a)) {
        if (!focus_) focus_ = 0;
        else if (*focus_ < keys_.size()) press(Key{keys_[*focus_]});
        else return press_button(*focus_ - keys_.size());
    }
    if (!input.touched) return;
    focus_.reset();
    if (const auto touched = bar_.at(input.x, input.y)) return press_button(*touched);
    const auto key = std::ranges::find_if(keys_, [&input](const Key& one) { return one.place.contains(input.x, input.y); });
    if (key != keys_.end()) press(Key{*key});
}

// Vers la touche ou le bouton le plus proche dans cette direction.
void SoftwareKeyboard::move_focus(int dx, int dy) {
    if (!focus_) {
        focus_ = 0;
        return;
    }
    const auto place = [this](std::size_t index) { return index < keys_.size() ? keys_[index].place : bar_.place(index - keys_.size()); };
    const auto from = place(*focus_);
    int nearest = 0x7fff;
    for (std::size_t index = 0; index < keys_.size() + slots_.size(); ++index) {
        const auto to = place(index);
        const auto across = (2 * to.x + to.width - 2 * from.x - from.width) / 2, down = (2 * to.y + to.height - 2 * from.y - from.height) / 2;
        const auto ahead = dx * across + dy * down, aside = std::abs(dx * down) + std::abs(dy * across);
        // Une autre rangée n'est pas à droite ni à gauche.
        if (ahead <= 0 || (dx != 0 && dy == 0 && aside > to.height / 2)) continue;
        if (const auto distance = dy == 0 ? ahead : 8 * ahead + aside; distance < nearest) {
            nearest = distance;
            focus_ = index;
        }
    }
}

std::u16string SoftwareKeyboard::shown_text() const {
    if (password_ == Password::none) return text_;
    std::u16string hidden(text_.size(), bullet);
    if (password_ == Password::hidden_later && since_typed_ < hiding_delay && cursor_ > 0) hidden[cursor_ - 1] = text_[cursor_ - 1];
    return hidden;
}

void SoftwareKeyboard::draw(Screen screen, Canvas& canvas) const {
    if (screen == Screen::top) {
        if (darken_) canvas.darken();
        return;
    }
    if (refusal_) return refusal_->draw(canvas);
    canvas.box({0, 0, canvas.width(), canvas.height()}, color::background);
    if (slots_.empty()) return;
    draw_text(canvas);
    draw_keys(canvas);
    auto bar = bar_;
    for (std::size_t index = 0; index < slots_.size(); ++index)
        bar.buttons()[index].enabled = valid() || state_.get<std::uint8_t>(field::button_submits + static_cast<std::size_t>(slots_[index])) == 0;
    bar.draw(canvas);
    if (focus_ && *focus_ >= keys_.size()) {
        const auto place = bar_.place(*focus_ - keys_.size());
        canvas.box({place.x + 6, place.y + place.height - 4, place.width - 12, 2}, color::text);
    }
}

// Trois lignes, autour de celle du curseur.
void SoftwareKeyboard::draw_text(Canvas& canvas) const {
    canvas.box(text_field, color::surface, 6);
    constexpr float x = text_field.x + 7;
    constexpr int shown_lines = 3;
    if (text_.empty()) canvas.text(x, text_field.y + 2, text_size, color::faint_text, hint_);
    const auto text = shown_text();
    const auto lines = wrap_text(text, text_field.width - 16, text_size);
    std::size_t cursor_line = 0, line_begin = 0;
    for (std::size_t line = 0, begin = 0; line < lines.size() && begin <= cursor_; begin += lines[line++].size()) {
        cursor_line = line;
        line_begin = begin;
    }
    const auto first = cursor_line < shown_lines ? 0 : cursor_line - shown_lines + 1;
    for (std::size_t line = first; line < std::min<std::size_t>(first + shown_lines, lines.size()); ++line)
        canvas.text(x, static_cast<float>(text_field.y + 2) + static_cast<float>(line - first) * text_size, text_size, color::text, lines[line]);
    const auto before = text_width(std::u16string_view{text}.substr(line_begin, cursor_ - line_begin), text_size);
    canvas.box({static_cast<int>(x + before), text_field.y + 4 + static_cast<int>(static_cast<float>(cursor_line - first) * text_size), 2, 15}, color::accent);
}

void SoftwareKeyboard::draw_keys(Canvas& canvas) const {
    for (std::size_t index = 0; index < keys_.size(); ++index) {
        const auto& [place, action, code, page] = keys_[index];
        const auto lit = (focus_ && *focus_ == index) || (action == Key::Action::shift && shifted_);
        canvas.box(place, lit ? color::accent : action == Key::Action::type ? color::key : color::surface, 5);
        const std::u16string_view typed = code == u'\n' ? u"↵" : std::u16string_view{&code, 1};
        const std::u16string_view page_name = page == KeyboardPage::letters ? u"abc" : page == KeyboardPage::accents ? u"éà" : u"&#?";
        const auto label = action == Key::Action::type ? typed : action == Key::Action::erase ? u"⌫" : action == Key::Action::shift ? u"⇧" : page_name;
        const auto usable = action != Key::Action::type || accepts(code);
        canvas.centered(place, page_ == KeyboardPage::digits ? 26 : 21, lit ? color::background : usable ? color::text : color::faint_text, label);
    }
}

} // namespace ravenemu::n3ds
