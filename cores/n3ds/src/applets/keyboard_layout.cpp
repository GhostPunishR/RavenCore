#include "applets/keyboard_layout.hpp"

#include <array>
#include <string_view>

namespace ravenemu::n3ds {

namespace {

constexpr int left = 5, top = 64, key_width = 31, key_height = 28, gap = 2;

using Rows = std::array<std::u16string_view, 4>;

Rows rows(KeyboardPage page, bool shifted, bool azerty) noexcept {
    switch (page) {
    case KeyboardPage::accents:
        return shifted ? Rows{u"ÀÂÄÁÃÅÆÇÈÉ", u"ÊËÌÍÎÏÑÒÔÖ", u"ÓÕØŒÙÛÜÚÝŸ", u"ÞÐŁŠŽČŘĘĄĞ"}
                       : Rows{u"àâäáãåæçèé", u"êëìíîïñòôö", u"óõøœùûüúýÿ", u"þðłšžčřęąß"};
    case KeyboardPage::symbols:
        return shifted ? Rows{u"¡¿«»“”„‘’…", u"½¼¾²³¹ªº±×", u"÷µ¶¤¢¬←↑→↓", u"♥♪☆△○□●■∞№"}
                       : Rows{u"!?@#%&*()/", u"+-=<>[]{}|", u"\"'`´^~_\\;:", u"€£$¥§°©®™•"};
    default: break;
    }
    if (azerty)
        return shifted ? Rows{u"1234567890", u"AZERTYUIOP", u"QSDFGHJKLM", u"WXCVBN?;:!"}
                       : Rows{u"1234567890", u"azertyuiop", u"qsdfghjklm", u"wxcvbn',.-"};
    return shifted ? Rows{u"1234567890", u"QWERTYUIOP", u"ASDFGHJKL\"", u"ZXCVBNM;:!"}
                   : Rows{u"1234567890", u"qwertyuiop", u"asdfghjkl'", u"zxcvbnm,.-"};
}

constexpr Rectangle cell(int column, int row, int columns = 1) noexcept {
    return {left + column * key_width, top + row * key_height, columns * key_width - gap, key_height - gap};
}

std::vector<Key> number_pad(const KeyboardOptions& options) {
    constexpr int width = 70, height = 33;
    const auto place = [](int column, int row) {
        return Rectangle{(320 - 3 * width) / 2 + column * width, top + row * (height + 1), width - gap, height - gap + 1};
    };
    std::vector<Key> keys;
    for (int digit = 0; digit < 9; ++digit)
        keys.push_back({place(digit % 3, digit / 3), Key::Action::type, static_cast<char16_t>(u'1' + digit), {}});
    if (options.left_of_zero != 0) keys.push_back({place(0, 3), Key::Action::type, options.left_of_zero, {}});
    keys.push_back({place(1, 3), Key::Action::type, u'0', {}});
    if (options.right_of_zero != 0) keys.push_back({place(2, 3), Key::Action::type, options.right_of_zero, {}});
    keys.push_back({{(320 + 3 * width) / 2, top, 48, height}, Key::Action::erase, 0, {}});
    return keys;
}

} // namespace

std::vector<Key> keyboard_keys(KeyboardPage page, bool shifted, const KeyboardOptions& options) {
    if (page == KeyboardPage::digits) return number_pad(options);
    std::vector<Key> keys;
    int row = 0;
    for (const auto line : rows(page, shifted, options.azerty)) {
        int column = 0;
        for (const auto code : line) keys.push_back({cell(column++, row), Key::Action::type, code, {}});
        ++row;
    }
    // Dernière rangée : majuscules, deux autres pages, espace, ligne suivante, effacer.
    keys.push_back({cell(0, row), Key::Action::shift, 0, {}});
    int column = 1;
    if (!options.letters_only)
        for (const auto other : {KeyboardPage::letters, KeyboardPage::accents, KeyboardPage::symbols})
            if (other != page) keys.push_back({cell(column++, row), Key::Action::change_page, 0, other});
    const int end = options.several_lines ? 7 : 8;
    keys.push_back({cell(column, row, end - column), Key::Action::type, u' ', {}});
    if (options.several_lines) keys.push_back({cell(7, row), Key::Action::type, u'\n', {}});
    keys.push_back({cell(8, row, 2), Key::Action::erase, 0, {}});
    return keys;
}

} // namespace ravenemu::n3ds
