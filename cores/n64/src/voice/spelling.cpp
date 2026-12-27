#include "voice/pronunciation.hpp"

#include <string_view>

namespace ravenemu::n64 {
namespace {

// Comme un anglophone lirait chaque son ; ceux du japonais, en rōmaji.
std::string_view letters_of(Phone phone) noexcept {
    switch (phone) {
    case Phone::silence:
    case Phone::voiced_silence: return "";
    case Phone::iy: return "ee";
    case Phone::ih: return "i";
    case Phone::eh: return "e";
    case Phone::ae: return "a";
    case Phone::ax:
    case Phone::ah: return "uh";
    case Phone::aa: return "ah";
    case Phone::ao: return "aw";
    case Phone::uh:
    case Phone::uw: return "oo";
    case Phone::ey: return "ay";
    case Phone::ay: return "eye";
    case Phone::oy: return "oy";
    case Phone::aw: return "ow";
    case Phone::ow: return "oh";
    case Phone::er: return "er";
    case Phone::ar: return "ar";
    case Phone::or_: return "or";
    case Phone::air: return "air";
    case Phone::ear: return "eer";
    case Phone::y: return "y";
    case Phone::w: return "w";
    case Phone::r:
    case Phone::flap: return "r";
    case Phone::l:
    case Phone::dark_l: return "l";
    case Phone::m: return "m";
    case Phone::n: return "n";
    case Phone::ng: return "ng";
    case Phone::h: return "h";
    case Phone::s: return "s";
    case Phone::z: return "z";
    case Phone::sh: return "sh";
    case Phone::zh: return "zh";
    case Phone::f:
    case Phone::f_u: return "f";
    case Phone::v: return "v";
    case Phone::th:
    case Phone::dh: return "th";
    case Phone::p: return "p";
    case Phone::t: return "t";
    case Phone::k: return "k";
    case Phone::b: return "b";
    case Phone::d: return "d";
    case Phone::g: return "g";
    case Phone::ch: return "ch";
    case Phone::jh: return "j";
    case Phone::a: return "a";
    case Phone::i: return "i";
    case Phone::u: return "u";
    case Phone::e: return "e";
    case Phone::o: return "o";
    case Phone::count: break;
    }
    return "";
}

} // namespace

std::string spelling(const Pronunciation& word) {
    std::string text;
    for (const auto phone : word) text += letters_of(phone);
    return text;
}

} // namespace ravenemu::n64
