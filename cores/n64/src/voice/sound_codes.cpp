#include "voice/pronunciation.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::n64 {
namespace {

// Les numéros vont de trois en trois, rangés par son ; les variantes d'un même
// son, selon ses voisins, se suivent. Ici, le premier numéro de chaque son.
struct Range { std::uint16_t first; Phone phone; };
constexpr std::array ranges{
    Range{0x003, Phone::silence}, Range{0x006, Phone::voiced_silence},
    Range{0x009, Phone::iy},  Range{0x03C, Phone::ih},  Range{0x05D, Phone::eh},  Range{0x07E, Phone::ae},
    Range{0x099, Phone::ax},  Range{0x0A8, Phone::ah},  Range{0x0D2, Phone::uw},  Range{0x0FF, Phone::uh},
    Range{0x123, Phone::ao},  Range{0x141, Phone::aa},  Range{0x174, Phone::ey},  Range{0x195, Phone::ay},
    Range{0x1CE, Phone::oy},  Range{0x1DD, Phone::aw},  Range{0x1F8, Phone::ow},  Range{0x219, Phone::ar},
    Range{0x21C, Phone::or_}, Range{0x222, Phone::er},  Range{0x23A, Phone::ar},  Range{0x270, Phone::er},
    Range{0x285, Phone::ear}, Range{0x294, Phone::er},  Range{0x2A3, Phone::ar},  Range{0x2A6, Phone::air},
    Range{0x2BB, Phone::or_}, Range{0x2DF, Phone::l},   Range{0x2EE, Phone::dark_l}, Range{0x2F1, Phone::r},
    Range{0x303, Phone::y},   Range{0x315, Phone::w},   Range{0x327, Phone::m},   Range{0x339, Phone::n},
    Range{0x34B, Phone::ng},  Range{0x35D, Phone::ch},  Range{0x363, Phone::jh},  Range{0x369, Phone::dh},
    Range{0x36F, Phone::b},   Range{0x381, Phone::d},   Range{0x393, Phone::g},   Range{0x3A5, Phone::p},
    Range{0x3B7, Phone::t},   Range{0x3C9, Phone::k},   Range{0x3DB, Phone::z},   Range{0x3E4, Phone::zh},
    Range{0x3E7, Phone::v},   Range{0x3ED, Phone::f},   Range{0x3F3, Phone::th},  Range{0x3F9, Phone::s},
    Range{0x3FF, Phone::sh},  Range{0x405, Phone::h},
};
// L'attaque d'une voyelle en début de mot : la gorge s'ouvre, rien à entendre.
constexpr std::uint16_t first_onset = 0x426;
constexpr std::uint16_t last_code = 0x43B;

} // namespace

Pronunciation from_sound_codes(std::span<const std::uint16_t> codes) {
    Pronunciation word;
    for (const auto code : codes) {
        if (code < ranges.front().first || code > last_code || code % 3 != 0) return {};
        if (code >= first_onset) continue;
        const auto after = std::ranges::upper_bound(ranges, code, {}, &Range::first);
        word.push_back((after - 1)->phone);
    }
    return word;
}

} // namespace ravenemu::n64
