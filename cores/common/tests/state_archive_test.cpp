#include "ravenemu/state_archive.hpp"

#include "check.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>
#include <vector>

// Champs que les archives des états instantanés savent écrire, et ce qu'elles refusent
// de relire.
namespace {

namespace state = ravenemu::state;
using ravenemu::detail::BinaryReader;
using ravenemu::detail::BinaryWriter;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

enum class Color : std::uint8_t { red, green, blue };

struct Part {
    template <class Archive>
    void serialize(Archive& archive) { archive(number); }
    std::uint16_t number{};
    bool operator==(const Part&) const = default;
};

struct Everything {
    template <class Archive>
    void serialize(Archive& archive) {
        archive(real, matrix);
        archive.choice(color, Color::blue);
        archive.optional(part);
        archive.optional(absent);
        archive.dynamic(blob, 8);
        archive.table(names, 4, [&archive](std::uint32_t& key, Part& value) { archive(key, value); });
        archive.bytes(raw);
    }
    float real{};
    std::array<std::array<float, 2>, 2> matrix{};
    Color color{};
    std::optional<Part> part, absent;
    std::vector<std::uint8_t> blob;
    std::map<std::uint32_t, Part> names;
    std::array<std::uint8_t, 3> raw{};
    bool operator==(const Everything&) const = default;
};

template <class Value>
std::vector<std::uint8_t> written(Value& value) {
    BinaryWriter out;
    state::Writer writer{out};
    writer(value);
    return std::move(out).take();
}
template <class Value>
void read(Value& value, const std::vector<std::uint8_t>& bytes) {
    BinaryReader in{bytes};
    state::Reader reader{in};
    reader(value);
    check(in.exhausted(), "tout l'état est relu");
}

Everything sample() {
    return {-0.5F, {{{1.5F, std::numeric_limits<float>::infinity()}, {0.0F, -3.0F}}}, Color::green, Part{7}, std::nullopt, {1, 2, 3}, {{5, {50}}, {9, {90}}}, {4, 5, 6}};
}

void round_trip_test() {
    auto source = sample();
    // Une valeur déjà là est remplacée ou retirée.
    Everything target{0, {}, {}, std::nullopt, Part{1}, {9}, {{1, {1}}}, {}};
    read(target, written(source));
    check(target == source, "aller-retour de tous les champs");
}

void damaged_test() {
    auto source = sample();
    const auto bytes = written(source);
    for (std::size_t size = 0; size < bytes.size(); ++size)
        expect_failure<ravenemu::SaveStateError>(
            [&] {
                Everything target;
                read(target, {bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size)});
            },
            "état tronqué accepté");
    const auto refused = [&bytes](std::size_t at, std::uint8_t value, const char* message) {
        auto damaged = bytes;
        damaged[at] = value;
        expect_failure<ravenemu::SaveStateError>(
            [&damaged] {
                Everything target;
                read(target, damaged);
            },
            message);
    };
    refused(20, 3, "couleur inconnue acceptée");
    refused(28, 9, "vecteur trop long accepté");
    refused(35, 5, "table trop longue acceptée");
    refused(45, 5, "clé en double acceptée");
}

// Une archive plus riche : les composants la reçoivent sous son vrai type.
class CountingWriter final : public state::BasicWriter<CountingWriter> {
public:
    using BasicWriter::BasicWriter;
    void count() { ++total; }
    int total{};
};
struct Counted {
    template <class Archive>
    void serialize(Archive& archive) { archive.count(); }
};

void derived_archive_test() {
    BinaryWriter out;
    CountingWriter writer{out};
    std::array<Counted, 3> values;
    writer(values);
    check(writer.total == 3, "l'archive garde son type jusque dans les composants");
}

} // namespace

int main() {
    round_trip_test();
    damaged_test();
    derived_archive_test();
}
