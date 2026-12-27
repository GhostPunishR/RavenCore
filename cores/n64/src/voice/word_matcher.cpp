#include "voice/word_matcher.hpp"

#include "voice/heard_speech.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>

// Chaque mot est une suite d'instants attendus. On cherche la façon la moins
// coûteuse de les faire défiler sous les trames entendues, chacun aussi
// longtemps qu'il faut : c'est un alignement par programmation dynamique, comme
// celui des reconnaisseurs des années 1990. Les poids ont été réglés sur des
// voix de synthèse ; aucune n'est dans ce dépôt.
namespace ravenemu::n64 {
namespace {

// D'une voix grave à une voix d'enfant.
constexpr std::array mouth_scales{0.93F, 1.01F, 1.11F, 1.22F, 1.37F};

constexpr float shape_weight = 0.178F;
constexpr float largest_difference = 21.5F; // en dB : au-delà, ce n'est plus le son mais un accident
constexpr float voicing_weight = 0.41F;
constexpr float level_weight = 0.057F;
constexpr float level_tolerance = 18;

constexpr float hold_weight = 0.61F;  // rester sur un son compte moins que le trouver
constexpr float found_bonus = 0.2F;
constexpr float overstay_cost = 1.33F; // par trame de trop sur un même son
constexpr float skip_cost = 1.5F;      // un son avalé
constexpr float edge_cost = 1.7F;      // de même au bord du mot, souvent mal découpé
constexpr std::size_t edge_skips = 2;

constexpr float never = std::numeric_limits<float>::infinity();

// Un instant d'un son : le son, et le rang de l'instant.
struct TargetId {
    Phone phone{};
    std::uint8_t rank = 0;
    auto operator<=>(const TargetId&) const = default;
};
const SpeechTarget& target_of(TargetId id) noexcept { return targets_of(id.phone)[id.rank]; }

struct Step {
    std::span<const float> costs; // un par trame
    unsigned stay = 1;            // trames permises
    bool optional = false;
};

// Ce que coûte chaque instant à chaque trame, pour une bouche donnée. Calculé
// à la demande : un dictionnaire n'emploie pas tous les sons.
class SoundCosts {
public:
    SoundCosts(const HeardSpeech& speech, float scale) : speech_(speech), scale_(scale) {}

    std::span<const float> of(TargetId id) { return between(id, id); }
    // Le passage d'un son à l'autre : à mi-chemin des deux.
    std::span<const float> between(TargetId from, TargetId to) {
        auto [place, missing] = costs_.try_emplace({from, to});
        if (missing) place->second = compute(from, to);
        return place->second;
    }

private:
    const SpeechShape& shape(TargetId id) {
        auto [place, missing] = shapes_.try_emplace(id);
        if (missing) {
            place->second = shape_of(target_of(id), scale_);
            flatten(place->second);
        }
        return place->second;
    }
    std::vector<float> compute(TargetId from, TargetId to) {
        const auto &first = target_of(from), &second = target_of(to);
        const auto &first_shape = shape(from), &second_shape = shape(to);
        SpeechShape expected{};
        for (std::size_t band = 0; band < expected.size(); ++band) expected[band] = (first_shape[band] + second_shape[band]) / 2;
        const float level = std::max((first.level + second.level) / 2, speech_.background + 3);
        const float voicing = (first.voicing + second.voicing) / 2;
        std::vector<float> costs;
        costs.reserve(speech_.frames.size());
        for (const auto& frame : speech_.frames) {
            const float gap = frame.level - level;
            if (first.kind == SpeechTarget::Kind::silence) {
                costs.push_back(2 * level_weight * std::max(gap - 4, 0.0F) + voicing_weight * std::max(frame.voicing - voicing, 0.0F));
                continue;
            }
            float difference = 0;
            for (std::size_t band = 0; band < expected.size(); ++band)
                difference += std::min(std::abs(frame.shape[band] - expected[band]), largest_difference);
            costs.push_back(shape_weight * difference / static_cast<float>(expected.size()) + level_weight * std::max(std::abs(gap) - level_tolerance, 0.0F)
                            + voicing_weight * std::abs(frame.voicing - voicing));
        }
        return costs;
    }

    const HeardSpeech& speech_;
    float scale_;
    std::map<TargetId, SpeechShape> shapes_;
    std::map<std::pair<TargetId, TargetId>, std::vector<float>> costs_;
};

std::vector<Step> steps_of(const Pronunciation& word, SoundCosts& costs) {
    const auto silent = [](TargetId id) { return target_of(id).kind == SpeechTarget::Kind::silence; };
    std::vector<Step> steps;
    std::optional<TargetId> last;
    for (const auto phone : word) {
        for (std::uint8_t rank = 0; rank < targets_of(phone).size(); ++rank) {
            const TargetId id{phone, rank};
            const auto& target = target_of(id);
            if (last && *last != id && !silent(*last) && !silent(id)) steps.push_back({costs.between(*last, id), 2, true});
            for (unsigned frame = 1; frame < target.shortest; ++frame) steps.push_back({costs.of(id), 1, false});
            steps.push_back({costs.of(id), static_cast<unsigned>(target.longest - target.shortest + 1), false});
            last = id;
        }
    }
    return steps;
}

struct Path {
    float cost = never;
    unsigned stayed = 0; // trames sur le même instant
};

// D'où vient la trame suivante, si l'instant `at` commence avec elle.
float cheapest_arrival(std::span<const Path> paths, std::span<const Step> steps, std::size_t at) noexcept {
    float best = never;
    float jump = 0;
    for (std::size_t back = 1; back <= 4 && back <= at; ++back) {
        best = std::min(best, paths[at - back].cost + jump);
        if (steps[at - back].optional) continue;
        if (jump > 0) break;
        jump = skip_cost;
    }
    return best;
}

// Le coût du meilleur alignement, ou `never`.
float align(std::span<const Step> steps, std::size_t frames) {
    std::vector<Path> now(steps.size()), before(steps.size());
    for (std::size_t frame = 0; frame < frames; ++frame) {
        std::swap(now, before);
        for (std::size_t at = 0; at < steps.size(); ++at) {
            const float cost = steps[at].costs[frame];
            Path stay, arrive;
            if (frame == 0) {
                if (at <= edge_skips) arrive.cost = edge_cost * static_cast<float>(at);
            } else {
                const unsigned stayed = before[at].stayed + 1;
                stay = {before[at].cost + hold_weight * cost + (stayed > steps[at].stay ? overstay_cost : 0.0F), stayed};
                arrive.cost = cheapest_arrival(before, steps, at);
            }
            arrive = {arrive.cost + cost - found_bonus, 1};
            now[at] = arrive.cost < stay.cost ? arrive : stay;
        }
    }
    float best = never;
    for (std::size_t skipped = 0; skipped <= edge_skips && skipped < steps.size(); ++skipped)
        best = std::min(best, now[steps.size() - 1 - skipped].cost + edge_cost * static_cast<float>(skipped));
    return best;
}

} // namespace

std::vector<WordMatch> match_words(std::span<const SpeechFrame> speech, std::span<const Pronunciation> words) {
    std::vector<WordMatch> matches;
    if (speech.empty()) return matches;
    std::vector<float> best(words.size(), never);
    for (const float scale : mouth_scales) {
        const auto heard = hear_speech(speech, scale);
        SoundCosts costs{heard, scale};
        for (std::size_t word = 0; word < words.size(); ++word) {
            if (!words[word].empty()) best[word] = std::min(best[word], align(steps_of(words[word], costs), speech.size()));
        }
    }
    for (std::size_t word = 0; word < words.size(); ++word) {
        if (best[word] < never) matches.push_back({word, std::max(best[word] / static_cast<float>(speech.size()), 0.0F)});
    }
    std::ranges::stable_sort(matches, {}, &WordMatch::distance);
    return matches;
}

} // namespace ravenemu::n64
