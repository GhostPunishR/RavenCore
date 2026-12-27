#include "voice/phone.hpp"

#include <algorithm>
#include <cmath>

namespace ravenemu::n64 {
namespace {

using enum SpeechTarget::Kind;

constexpr std::size_t phone_count = static_cast<std::size_t>(Phone::count);
constexpr std::size_t most_targets = 2;

struct Recipe {
    std::array<SpeechTarget, most_targets> targets{};
    std::size_t count = 0;
};

constexpr SpeechTarget vowel(float f1, float f2, float f3, float level = -3, std::uint8_t shortest = 1, std::uint8_t longest = 16) {
    return {voice, {f1, f2, f3}, level, 1.0F, shortest, longest};
}
constexpr SpeechTarget noise(float centre, float low, float high, float depth, float level, float voicing, std::uint8_t shortest, std::uint8_t longest) {
    return {breath, {centre, low, high}, level, voicing, shortest, longest, depth};
}
constexpr SpeechTarget hush(float level, float voicing, std::uint8_t shortest, std::uint8_t longest) { return {silence, {}, level, voicing, shortest, longest}; }

constexpr Recipe one(SpeechTarget a) { return {{a}, 1}; }
constexpr Recipe two(SpeechTarget a, SpeechTarget b) { return {{a, b}, 2}; }

constexpr Recipe recipe(Phone phone) {
    constexpr auto closure = hush(-40, 0, 1, 8);
    constexpr auto voiced_closure = hush(-28, 0.6F, 1, 7);
    switch (phone) {
    case Phone::silence: return one(closure);
    case Phone::voiced_silence: return one(voiced_closure);
    case Phone::iy: return one(vowel(285, 2300, 3000, -5, 2));
    case Phone::ih: return one(vowel(400, 1950, 2570, -4, 2));
    case Phone::eh: return one(vowel(550, 1800, 2500, -2, 2));
    case Phone::ae: return one(vowel(690, 1690, 2430, -1, 2));
    case Phone::ax: return one(vowel(500, 1450, 2450, -6, 1, 10));
    case Phone::ah: return one(vowel(640, 1220, 2450, -2, 2));
    case Phone::aa: return one(vowel(730, 1130, 2480, -1, 2));
    case Phone::ao: return one(vowel(590, 900, 2450, -2, 2));
    case Phone::uh: return one(vowel(450, 1080, 2300, -4, 2));
    case Phone::uw: return one(vowel(330, 1200, 2300, -9, 2));
    case Phone::ey: return two(vowel(500, 1900, 2540, -2), vowel(330, 2200, 2850, -5));
    case Phone::ay: return two(vowel(730, 1200, 2500, -1, 2), vowel(400, 1950, 2600, -5));
    case Phone::oy: return two(vowel(560, 880, 2450, -2, 2), vowel(380, 1950, 2600, -5));
    case Phone::aw: return two(vowel(720, 1250, 2500, -1, 2), vowel(450, 950, 2350, -5));
    case Phone::ow: return two(vowel(540, 1020, 2400, -2), vowel(380, 850, 2300, -5));
    case Phone::er: return one(vowel(480, 1300, 1800, -8, 2));
    case Phone::ar: return two(vowel(700, 1120, 2350, -1), vowel(500, 1250, 1650, -5));
    case Phone::or_: return two(vowel(520, 850, 2350, -2), vowel(450, 1150, 1650, -5));
    case Phone::air: return two(vowel(550, 1750, 2400, -2), vowel(480, 1400, 1700, -5));
    case Phone::ear: return two(vowel(320, 2150, 2800, -4), vowel(450, 1400, 1700, -6));
    case Phone::y: return one(vowel(280, 2150, 2950, -10, 1, 6));
    case Phone::w: return one(vowel(330, 760, 2250, -13, 1, 7));
    case Phone::r: return one(vowel(360, 1150, 1700, -12, 1, 7));
    case Phone::l: return one(vowel(360, 1200, 2750, -9, 1, 7));
    case Phone::dark_l: return one(vowel(460, 850, 2650, -9, 1, 10));
    case Phone::m: return one(vowel(270, 1100, 2150, -16, 1, 9));
    case Phone::n: return one(vowel(270, 1600, 2500, -14, 1, 9));
    case Phone::ng: return one(vowel(270, 1950, 2600, -15, 1, 10));
    case Phone::h: return one(noise(1500, 500, 4000, 10, -22, 0.4F, 1, 7));
    case Phone::s: return one(noise(5600, 3900, 7600, 18, -14, 0, 2, 14));
    case Phone::z: return one(noise(5600, 3900, 7600, 16, -17, 0.4F, 2, 11));
    case Phone::sh: return one(noise(3400, 2200, 6500, 18, -12, 0, 2, 14));
    case Phone::zh: return one(noise(3400, 2200, 6500, 14, -17, 0.5F, 2, 10));
    case Phone::f: return one(noise(4500, 1200, 7600, 9, -26, 0, 2, 12));
    case Phone::v: return one(noise(600, 100, 4000, 14, -20, 0.8F, 1, 8));
    case Phone::th: return one(noise(5000, 1400, 7600, 9, -28, 0, 2, 11));
    case Phone::dh: return one(noise(600, 100, 4000, 14, -19, 0.8F, 1, 6));
    case Phone::p: return one(noise(1000, 300, 4000, 10, -25, 0.1F, 1, 6));
    case Phone::t: return one(noise(4200, 2300, 7600, 14, -18, 0, 1, 7));
    case Phone::k: return one(noise(2100, 1000, 4000, 10, -18, 0, 1, 7));
    case Phone::b: return one(vowel(380, 1050, 2300, -15, 1, 3));
    case Phone::d: return one(vowel(350, 1750, 2700, -15, 1, 3));
    case Phone::g: return one(vowel(330, 1900, 2350, -15, 1, 4));
    case Phone::ch: return one(noise(3500, 2200, 6500, 18, -12, 0, 2, 9));
    case Phone::jh: return one(noise(3400, 2200, 6500, 15, -15, 0.3F, 1, 7));
    case Phone::a: return one(vowel(720, 1300, 2550, -1));
    case Phone::i: return one(vowel(300, 2250, 3000, -5));
    case Phone::u: return one(vowel(340, 1250, 2300, -6));
    case Phone::e: return one(vowel(480, 1950, 2600, -3));
    case Phone::o: return one(vowel(480, 850, 2450, -3));
    case Phone::flap: return one(vowel(400, 1500, 2550, -12, 1, 3));
    case Phone::f_u: return one(noise(1800, 700, 6000, 10, -27, 0.1F, 1, 7));
    case Phone::count: break;
    }
    return {};
}

constexpr auto recipes = [] {
    std::array<Recipe, phone_count> table{};
    for (std::size_t i = 0; i < phone_count; ++i) table[i] = recipe(static_cast<Phone>(i));
    return table;
}();

// Puissance à la fréquence `f` après une résonance, 1 dans le grave.
double resonance(double f, double centre, double bandwidth) noexcept {
    const double a = centre * centre + bandwidth * bandwidth / 4.0;
    const double lower = (f - centre) * (f - centre) + bandwidth * bandwidth / 4.0;
    const double upper = (f + centre) * (f + centre) + bandwidth * bandwidth / 4.0;
    return a * a / (lower * upper);
}

double voice_power(const SpeechTarget& target, double scale, double f) noexcept {
    double power = 1.0;
    for (const auto formant : target.frequencies) power *= resonance(f, formant * scale, 40.0 + formant * scale * 0.035);
    power *= resonance(f, 3500.0 * scale, 250.0);
    power *= resonance(f, 4500.0 * scale, 350.0);
    // La voix perd 12 dB par octave et la bouche en rend 6. Les résonances plus
    // hautes que celles-ci relèvent un peu l'aigu ; les cordes vocales, le grave.
    const double source = 1.0 / (1.0 + (f / 250.0) * (f / 250.0));
    const double hum = 1.0 + 6.5 * std::exp(-(f / 200.0) * (f / 200.0));
    return power * hum * source * source * f * f * std::pow(1.0 + f / 500.0, 2.0 / 3.0);
}

double breath_power(const SpeechTarget& target, double scale, double f) noexcept {
    // Une bouche plus courte change peu le souffle des dents.
    const double shift = std::sqrt(scale);
    const double centre = target.frequencies[0] * shift;
    const double edge = f < centre ? target.frequencies[1] * shift : target.frequencies[2] * shift;
    const double distance = std::log(f / centre) / std::log(edge / centre);
    // 0 dB au centre, -6 dB au bord, et plus loin jusqu'à un plancher.
    return std::pow(10.0, -std::min(6.0 * distance * distance, static_cast<double>(target.depth)) / 10.0);
}

double emphasis(double f) noexcept {
    const double angle = 2.0 * 3.14159265358979 * f / speech::sample_rate;
    return 1.0 + speech::pre_emphasis * speech::pre_emphasis - 2.0 * speech::pre_emphasis * std::cos(angle);
}

} // namespace

std::span<const SpeechTarget> targets_of(Phone phone) noexcept {
    const auto& found = recipes[static_cast<std::size_t>(phone)];
    return std::span{found.targets}.first(found.count);
}

SpeechShape shape_of(const SpeechTarget& target, float scale) noexcept {
    SpeechShape shape{};
    if (target.kind == silence) return shape;
    constexpr int steps = 8;
    float mean = 0;
    for (std::size_t band = 0; band < shape.size(); ++band) {
        const double low = speech::band_edges[band], high = speech::band_edges[band + 1];
        double power = 0;
        for (int step = 0; step < steps; ++step) {
            const double f = low + (high - low) * (step + 0.5) / steps;
            power += target.kind == voice ? voice_power(target, scale, f) * emphasis(f) : breath_power(target, scale, f);
        }
        shape[band] = static_cast<float>(10.0 * std::log10(power / steps + 1e-12));
        mean += shape[band] / static_cast<float>(shape.size());
    }
    for (auto& value : shape) value -= mean;
    return shape;
}

} // namespace ravenemu::n64
