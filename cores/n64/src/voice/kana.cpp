#include "voice/pronunciation.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace ravenemu::n64 {
namespace {

// Le son de chaque kana, dans l'ordre du Shift-JIS, le même pour les hiraganas et
// les katakanas. « * » : la petite marque qui double la consonne suivante.
constexpr std::array<std::string_view, 86> syllables{
    "a", "a", "i", "i", "u", "u", "e", "e", "o", "o", "ka", "ga", "ki", "gi", "ku", "gu", "ke", "ge", "ko", "go", "sa", "za",
    "shi", "ji", "su", "zu", "se", "ze", "so", "zo", "ta", "da", "chi", "ji", "*", "tsu", "zu", "te", "de", "to", "do", "na", "ni",
    "nu", "ne", "no", "ha", "ba", "pa", "hi", "bi", "pi", "fu", "bu", "pu", "he", "be", "pe", "ho", "bo", "po", "ma", "mi", "mu",
    "me", "mo", "ya", "ya", "yu", "yu", "yo", "yo", "ra", "ri", "ru", "re", "ro", "wa", "wa", "i", "e", "o", "n", "bu", "ka", "ke"};
constexpr std::uint16_t first_hiragana = 0x829F, last_hiragana = 0x82F1;
constexpr std::uint16_t first_katakana = 0x8340, last_katakana = 0x8396;
constexpr std::uint16_t katakana_gap = 0x837F; // un code que le Shift-JIS n'emploie pas
constexpr std::uint16_t long_mark = 0x815B;    // ー

std::optional<std::size_t> syllable_of(std::uint16_t character) noexcept {
    if (character >= first_hiragana && character <= last_hiragana) return character - first_hiragana;
    if (character < first_katakana || character > last_katakana || character == katakana_gap) return std::nullopt;
    return character - first_katakana - (character > katakana_gap ? 1U : 0U);
}

// Les petits ぁぃぅぇぉ, ゃゅょ et ゎ prennent la place de la voyelle d'avant.
constexpr bool is_small(std::size_t syllable) noexcept {
    return (syllable < 10 && syllable % 2 == 0) || syllable == 66 || syllable == 68 || syllable == 70 || syllable == 77;
}

constexpr bool is_vowel(Phone phone) noexcept { return phone >= Phone::a && phone <= Phone::o; }

Phone vowel_of(char letter) noexcept {
    switch (letter) {
    case 'a': return Phone::a;
    case 'i': return Phone::i;
    case 'u': return Phone::u;
    case 'e': return Phone::e;
    default: return Phone::o;
    }
}

struct Consonant { std::string_view letters; Phone phone; Phone closure; };
// La bouche se ferme avant celles qui éclatent.
constexpr auto open_mouth = Phone::count;
constexpr std::array consonants{
    Consonant{"k", Phone::k, Phone::silence},     Consonant{"g", Phone::g, Phone::voiced_silence}, Consonant{"s", Phone::s, open_mouth},
    Consonant{"z", Phone::z, open_mouth},         Consonant{"sh", Phone::sh, open_mouth},          Consonant{"j", Phone::jh, Phone::voiced_silence},
    Consonant{"t", Phone::t, Phone::silence},     Consonant{"d", Phone::d, Phone::voiced_silence}, Consonant{"ch", Phone::ch, Phone::silence},
    Consonant{"n", Phone::n, open_mouth},         Consonant{"h", Phone::h, open_mouth},            Consonant{"b", Phone::b, Phone::voiced_silence},
    Consonant{"p", Phone::p, Phone::silence},     Consonant{"f", Phone::f_u, open_mouth},          Consonant{"m", Phone::m, open_mouth},
    Consonant{"y", Phone::y, open_mouth},         Consonant{"r", Phone::flap, open_mouth},         Consonant{"w", Phone::w, open_mouth},
};

void add_consonant(Pronunciation& word, std::string_view letters) {
    if (letters == "ts") {
        add_consonant(word, "t");
        word.push_back(Phone::s);
        return;
    }
    for (const auto& consonant : consonants) {
        if (consonant.letters != letters) continue;
        if (consonant.closure != open_mouth && !word.empty()) word.push_back(consonant.closure);
        word.push_back(consonant.phone);
    }
}

// « ki » puis un petit « ya » font « kya » ; « shi » et « ya », « sha » ; « fu » et
// « a », « fa » ; « u » et « i », « wi ».
void add_small(Pronunciation& word, std::string_view syllable) {
    const bool merges = !word.empty() && is_vowel(word.back());
    if (merges) word.pop_back();
    const bool alone = merges && (word.empty() || is_vowel(word.back()));
    const auto before = word.empty() ? Phone::count : word.back();
    const bool already_soft = before == Phone::sh || before == Phone::ch || before == Phone::jh;
    if (syllable.size() > 1) {
        if (!already_soft) add_consonant(word, syllable.substr(0, 1));
    } else if (alone) {
        word.push_back(Phone::w);
    }
    word.push_back(vowel_of(syllable.back()));
}

} // namespace

Pronunciation from_kana(std::span<const std::uint16_t> characters) {
    Pronunciation word;
    for (const auto character : characters) {
        if (character == long_mark) {
            if (word.empty() || !is_vowel(word.back())) return {};
            word.push_back(word.back());
            continue;
        }
        const auto index = syllable_of(character);
        if (!index) return {};
        const auto syllable = syllables[*index];
        if (syllable == "*") word.push_back(Phone::silence);
        else if (syllable == "n") word.push_back(Phone::n);
        else if (is_small(*index)) add_small(word, syllable);
        else {
            add_consonant(word, syllable.substr(0, syllable.size() - 1));
            word.push_back(vowel_of(syllable.back()));
        }
    }
    return word;
}

} // namespace ravenemu::n64
