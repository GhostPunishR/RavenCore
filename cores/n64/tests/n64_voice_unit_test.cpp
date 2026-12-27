#include "check.hpp"
#include "joybus_host.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"
#include "speech_synthesizer.hpp"
#include "test_rom.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <vector>

// Le micro sur le bus des manettes : ses commandes, son dictionnaire et ses
// réponses, puis ce qu'il garde dans un état instantané.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

using Numbers = std::vector<std::uint16_t>;

constexpr std::size_t port = 3;

// « see », « oh » et « key », en numéros de sons.
const std::vector<Numbers> american_words{{0x3F9, 0x009}, {0x1F8}, {0x3C9, 0x009}};

std::vector<std::int16_t> say_oh() {
    return SpeechSynthesizer{}.pause(300).vowel(540, 1000, 2400, 160).vowel(390, 850, 2350, 160, 0.7).pause(700).samples_with_noise();
}

struct Results {
    std::uint8_t error = 0;
    Numbers numbers; // les 18 nombres, sans la somme de contrôle
    [[nodiscard]] std::uint16_t errors() const { return numbers[2]; }
    [[nodiscard]] std::uint16_t count() const { return numbers[3]; }
    [[nodiscard]] std::uint16_t word(std::size_t rank) const { return numbers[7 + 2 * rank]; }
    [[nodiscard]] std::uint16_t deviance(std::size_t rank) const { return numbers[8 + 2 * rank]; }
};

// Un jeu qui parle au micro par la PIF.
struct Game : JoybusHost {
    explicit Game(VoiceRegion region = VoiceRegion::american) { chip.port(port).plug_voice_unit(region); }

    VoiceUnit& unit() { return *chip.port(port).voice_unit(); }
    // Bit 0 : prêt à recevoir ; à zéro, il y a du nouveau à lire.
    bool ready() { return (send(port, {0x00}, 3).bytes[2] & 1U) != 0; }
    unsigned mode() {
        const auto reply = send(port, {0x0B, 0, 0}, 3);
        return static_cast<unsigned>(reply.bytes[0] | (reply.bytes[1] << 8U));
    }
    std::uint8_t run(std::uint8_t operation, std::uint8_t argument) { return send(port, {0x0C, 0, 0, operation, 0, argument, 0}, 1).bytes[0]; }
    void configure(std::uint32_t address) {
        const auto word = with_checksum(address);
        const auto reply = send(port, {0x0D, static_cast<std::uint8_t>(word >> 8U), static_cast<std::uint8_t>(word)}, 1);
        check(reply.error == 0 && reply.bytes[0] == 0, "réglage accepté");
    }
    void packet(const Numbers& numbers) {
        Bytes sent{0x0A, 0, 0};
        for (const auto number : numbers) {
            sent.push_back(static_cast<std::uint8_t>(number));
            sent.push_back(static_cast<std::uint8_t>(number >> 8U));
        }
        check(sent.size() == 23 && send(port, sent, 1).error == 0, "paquet accepté");
    }
    // Des nombres rangés à droite de `packets` paquets, derrière leur marqueur.
    void send_entry(Numbers numbers, std::size_t packets) {
        numbers.insert(numbers.begin(), packets * 10 - numbers.size(), 0);
        for (std::size_t at = 0; at < numbers.size(); at += 10)
            packet(Numbers(numbers.begin() + static_cast<std::ptrdiff_t>(at), numbers.begin() + static_cast<std::ptrdiff_t>(at + 10)));
    }
    void send_american(const Numbers& sounds) {
        Numbers entry{0x0003, 0x0000, 0x0020, static_cast<std::uint16_t>(sounds.size())};
        entry.insert(entry.end(), sounds.begin(), sounds.end());
        unsigned sum = 0;
        for (std::size_t i = 2; i < entry.size(); ++i) sum += entry[i];
        entry.push_back(static_cast<std::uint16_t>(0U - sum));
        entry.push_back(0);
        send_entry(entry, 4);
    }
    void send_japanese(const Numbers& characters, std::size_t packets) {
        Numbers entry{0x0003, 0x0000};
        entry.insert(entry.end(), characters.begin(), characters.end());
        entry.push_back(0);
        send_entry(entry, packets);
    }
    void teach() {
        run(2, static_cast<std::uint8_t>(american_words.size()));
        for (const auto& word : american_words) send_american(word);
    }
    Results results() {
        run(0, 6);
        const auto reply = send(port, {0x09, 0, 0}, 37);
        Results results{reply.error, {}};
        for (std::size_t i = 0; i < 18; ++i) results.numbers.push_back(static_cast<std::uint16_t>(reply.bytes[2 * i] | (reply.bytes[2 * i + 1] << 8U)));
        return results;
    }
    // Le son arrive par trames d'image, comme de l'hôte. Rend les modes traversés.
    std::vector<unsigned> hear(const std::vector<std::int16_t>& samples) {
        std::vector<unsigned> modes{mode()};
        for (std::size_t at = 0; at < samples.size(); at += 267) {
            unit().hear(std::span{samples}.subspan(at, std::min<std::size_t>(267, samples.size() - at)));
            if (const auto now = mode(); now != modes.back()) modes.push_back(now);
        }
        return modes;
    }
};

void it_replaces_the_controller() {
    Game game;
    game.chip.port(port).set_controller({.connected = true});
    const auto identity = game.send(port, {0x00}, 3);
    check(identity.error == 0 && identity.bytes == Bytes({0x00, 0x01, 0x00}), "il s'identifie, avec du nouveau à lire");
    check(game.send(port, {0x01}, 4).error == 0x80, "il n'a pas de boutons");
    check(game.send(0, {0x00}, 3).bytes[0] == 0x05, "les autres prises gardent leur manette");
    game.chip.port(port).unplug_voice_unit();
    check(game.send(port, {0x00}, 3).bytes[0] == 0x05 && game.chip.port(port).voice_unit() == nullptr, "débranché, la manette revient");
}

void modes_and_checksums() {
    Game game;
    const auto first = game.send(port, {0x0B, 0, 0}, 3);
    check(first.bytes == Bytes({0x01, 0x00, 0x97}), "un appareil américain, à l'allumage");
    check(game.ready(), "l'état est lu");
    check(game.run(0, 1) == 0x97 && !game.ready(), "une commande rend sa somme, et change l'état");
    for (const std::uint32_t address : {0x1E00U, 0x6E00U, 0x0800U, 0x5600U, 0x0300U}) game.configure(address);
    check(game.mode() == 1, "toujours sans dictionnaire");
    game.run(2, 5);
    check(game.mode() == 0, "un dictionnaire vide");
    game.run(5, 0);
    check(game.mode() == 1, "il écoute");
    game.run(0, 7);
    check(game.mode() == 0, "il n'écoute plus");
    Game japanese{VoiceRegion::japanese};
    check(japanese.mode() == 0, "un appareil japonais, à l'allumage");
    check(game.send(port, {0x0C, 0, 0, 5}, 1).error == 0x80 && game.send(port, {0x0A, 0, 0, 1}, 1).error == 0x80 && game.send(port, {0x0B}, 3).error == 0x80,
          "une commande incomplète reste sans réponse");
    check(game.send(port, {0x02, 0, 0}, 33).error == 0x80, "une commande de manette aussi");
}

void resetting_the_channel_forgets_the_mode() {
    Game game;
    game.teach();
    check(game.mode() == 0 && game.ready(), "un dictionnaire est là");
    auto ram = game.chip.ram();
    std::ranges::fill(ram, std::uint8_t{0});
    ram[port] = 0xFD;
    ram[port + 1] = 0xFE;
    ram[63] = 1;
    game.chip.written();
    game.chip.before_read();
    check(!game.ready() && game.mode() == 1, "la prise réinitialisée, l'appareil repart comme à l'allumage");
}

void dictionary_is_read() {
    Game game;
    game.teach();
    check(game.unit().word_count() == 3, "trois mots");
    for (std::size_t i = 0; i < 3; ++i) check(game.unit().expected_word(i) == from_sound_codes(american_words[i]), "chaque mot a ses sons");
    check(game.unit().expected_word(3).empty(), "et pas un de plus");
    Numbers longest(33, 0x009);
    longest[4] = 0x003; // un silence n'est pas un marqueur
    game.send_american(longest);
    check(game.unit().expected_word(3).size() == 33, "le mot le plus long tient dans quatre paquets");
    game.send_entry({0x0003, 0x0000, 0x0020, 0x0001, 0x0009, 0x1234, 0x0000}, 4);
    game.send_entry({0x0003, 0x0000, 0x0020, 0x0002, 0x0009, 0xFFD5, 0x0000}, 4);
    // Un nombre de sons faux, puis un mot plus long que ne le permet l'appareil.
    game.send_entry({0x0003, 0x0000, 0x0020, 0x0001, 0x0009, 0x000C, 0xFFCA, 0x0000}, 4);
    Numbers endless{0x0003, 0x0000, 0x0020, 45};
    endless.insert(endless.end(), 45, 0x009);
    endless.push_back(static_cast<std::uint16_t>(0x10000 - (0x20 + 45 + 45 * 9)));
    endless.push_back(0);
    game.send_entry(endless, 6);
    check(game.unit().word_count() == 8, "un mot abîmé garde sa place");
    for (std::size_t i = 4; i < 8; ++i) check(game.unit().expected_word(i).empty(), "vide");
    game.run(2, 1);
    check(game.unit().word_count() == 0, "le dictionnaire s'efface");
    for (int i = 0; i < 260; ++i) game.send_american({0x009});
    check(game.unit().word_count() == VoiceUnit::most_words, "il a une fin");
}

void japanese_dictionary_is_read() {
    Game game{VoiceRegion::japanese};
    game.run(2, 2);
    game.send_japanese({0x82A9, 0x82A2}, 1);
    game.send_japanese({0x82A9, 0x82A2, 0x82A9, 0x82A2, 0x82A9, 0x82A2, 0x82A9, 0x82A2, 0x82A9}, 2);
    check(game.unit().word_count() == 2 && game.unit().expected_word(0) == from_kana(Numbers{0x82A9, 0x82A2}), "un mot court tient dans un paquet");
    check(game.unit().expected_word(1).size() == from_kana(Numbers{0x82A9, 0x82A2, 0x82A9, 0x82A2, 0x82A9, 0x82A2, 0x82A9, 0x82A2, 0x82A9}).size(),
          "un long, dans deux");
}

void mask_chooses_the_words() {
    Game game;
    game.run(2, 20);
    for (int i = 0; i < 20; ++i) game.send_american({0x009});
    game.send_entry({0x0004, 0x8001, 0x0008}, 2);
    std::vector<std::size_t> expected;
    for (std::size_t i = 0; i < 20; ++i)
        if (!game.unit().expected_word(i).empty()) expected.push_back(i);
    check(expected == std::vector<std::size_t>({0, 15, 19}), "un bit par mot attendu");
    game.send_american({0x009});
    check(game.unit().word_count() == 21, "après un masque, un mot reste un mot");
    // Un long dictionnaire : son masque vient dans le paquet qui suit son marqueur.
    game.run(2, 160);
    for (int i = 0; i < 160; ++i) game.send_american({0x009});
    check(!game.unit().expected_word(1).empty(), "le masque d'avant est oublié");
    game.send_entry({0x0004, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x8000}, 2);
    check(game.unit().expected_word(0).empty() && game.unit().expected_word(158).empty() && !game.unit().expected_word(159).empty(), "seul le dernier mot est attendu");
}

void a_spoken_word_is_recognized() {
    Game game;
    game.teach();
    game.run(5, 0);
    check(game.hear(say_oh()) == std::vector<unsigned>({1, 5, 0}), "il attend, entend, puis a fini");
    const auto results = game.results();
    check(results.error == 0 && results.numbers[0] == 0x80 && results.numbers[1] == 0x0F && results.numbers[17] == 0x40, "la forme de la réponse");
    check(results.errors() == 0 && results.count() >= 1 && results.word(0) == 1, "le bon mot en premier");
    check(results.deviance(0) < 1300 && results.deviance(0) <= results.deviance(1) && results.deviance(1) <= results.deviance(2), "du plus proche au plus lointain");
    check(results.word(3) == 0x7FFF && results.word(4) == 0x7FFF, "trois mots, donc trois résultats");
    check(results.deviance(1) > 1600 && results.count() == 1, "les autres ne comptent pas");
    check(results.numbers[4] > 1000 && results.numbers[4] < 2200 && results.numbers[5] > 800, "les niveaux d'une voix ordinaire");
    check(results.numbers[6] >= 300 && results.numbers[6] <= 420 && results.numbers[6] % 16 == 0, "la durée, en millisecondes");
    // Sans nouvel ordre, il n'écoute plus.
    check(game.hear(say_oh()) == std::vector<unsigned>({0}), "il n'écoute qu'une fois");
    // Le masque écarte le bon mot : il n'est pas rendu.
    game.send_entry({0x0004, 0x0005}, 2);
    game.run(5, 0);
    static_cast<void>(game.hear(say_oh()));
    const auto masked = game.results();
    check(masked.word(0) != 1 && masked.word(1) != 1 && masked.word(2) == 0x7FFF, "un mot non attendu n'est pas reconnu");
}

void only_the_closest_words_count() {
    Game game;
    game.run(2, 3);
    // « oh », « awe » et « or » se ressemblent.
    for (const auto& sounds : {Numbers{0x1F8}, Numbers{0x123}, Numbers{0x21C}}) game.send_american(sounds);
    game.run(5, 0);
    static_cast<void>(game.hear(say_oh()));
    const auto results = game.results();
    check(results.word(0) == 0 && results.deviance(1) < 1600, "un voisin serait accepté seul");
    check(results.count() == 1 && results.deviance(1) > results.deviance(0) + 100, "mais ne compte pas derrière un mot bien plus proche");
}

void the_microphone_can_be_closed() {
    Game game;
    game.teach();
    game.configure(0x0000);
    game.run(5, 0);
    check(game.hear(say_oh()) == std::vector<unsigned>({1}), "micro coupé, il attend toujours");
    game.configure(0x0800);
    check(game.hear(say_oh()) == std::vector<unsigned>({1, 5, 0}), "rouvert, il entend");
}

void noise_is_refused() {
    Game game;
    game.teach();
    game.run(5, 0);
    const auto bang = SpeechSynthesizer{}.pause(300).breath(700, 3000, 60, 1).pause(700).samples_with_noise();
    static_cast<void>(game.hear(bang));
    const auto results = game.results();
    check(game.mode() == 0 && results.errors() == 0x4000 && results.count() == 0, "un choc n'est pas un mot");
    game.run(5, 0);
    static_cast<void>(game.hear(SpeechSynthesizer{}.pause(300).vowel(540, 1000, 2400, 60, 0.04).vowel(540, 1000, 2400, 8, 12).pause(700).samples_with_noise()));
    check(game.mode() == 0 && game.results().word(0) == 0x7FFF, "un claquement après un souffle n'est comparé à rien");
}

void a_noisy_room_is_reported() {
    Game game;
    game.teach();
    game.run(5, 0);
    static_cast<void>(game.hear(SpeechSynthesizer{120, 1, 1500}.pause(1500).vowel(540, 1000, 2400, 300).pause(900).samples_with_noise(120)));
    check((game.results().errors() & 0x8000U) != 0, "une voix à peine plus forte que le bruit le dit");
}

void a_word_can_be_chosen_by_hand() {
    Game game;
    game.teach();
    const std::vector<std::int16_t> silence(16'000);
    game.unit().say(2);
    check(game.hear(silence) == std::vector<unsigned>({0}), "il attend que le jeu écoute");
    game.run(5, 0);
    check(game.hear(silence) == std::vector<unsigned>({1, 5, 0}), "puis le dit");
    const auto results = game.results();
    check(results.errors() == 0 && results.count() == 1 && results.word(0) == 2 && results.word(1) == 0x7FFF, "seul ce mot est rendu");
    game.run(5, 0);
    check(game.hear(silence) == std::vector<unsigned>({1}), "une seule fois");
    game.unit().say(3);
    check(game.hear(silence) == std::vector<unsigned>({1}), "un mot qui n'existe pas n'est pas dit");
    game.unit().say(0);
    game.teach();
    game.run(5, 0);
    check(game.hear(silence) == std::vector<unsigned>({1}), "un nouveau dictionnaire l'oublie");
}

// Une console entière : l'état reprend au milieu d'un mot.
void state_keeps_the_conversation() {
    const auto make = [] { return std::make_unique<Machine>(build_rom()); };
    const auto talk = [](Machine& machine) -> VoiceUnit& { return *machine.voice_unit(port); };
    auto first = make();
    const auto plain_size = first->save_state().size();
    first->plug_voice_unit(port, VoiceRegion::japanese);
    auto& unit = talk(*first);
    const auto send = [](VoiceUnit& to, Bytes bytes) { return to.answer(bytes); };
    static_cast<void>(send(unit, {0x0C, 0, 0, 2, 0, 1, 0}));
    static_cast<void>(send(unit, {0x0A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0xA8, 0x82, 0x5B, 0x81, 0, 0})); // おー
    static_cast<void>(send(unit, {0x0C, 0, 0, 5, 0, 0, 0}));
    const auto speech = say_oh();
    const std::size_t half = speech.size() / 2;
    unit.hear(std::span{speech}.first(half));
    const auto state = first->save_state();
    check(state.size() > plain_size && state.size() - plain_size <= VoiceUnit::largest_state, "l'état contient le micro, sans dépasser ce qui est annoncé");
    auto second = make();
    second->load_state(state);
    check(second->voice_unit(port) != nullptr && second->voice_unit(0) == nullptr, "le micro revient avec l'état");
    check(second->save_state() == state, "à l'identique");
    for (auto* machine : {first.get(), second.get()}) talk(*machine).hear(std::span{speech}.subspan(half));
    const auto wanted = send(unit, {0x09, 0, 0}), found = send(talk(*second), {0x09, 0, 0});
    check(wanted.bytes == found.bytes && found.bytes[14] == 0 && found.bytes[15] == 0, "et reconnaît le même mot");
    auto damaged = state;
    damaged.resize(damaged.size() - 9);
    expect_failure<ravenemu::SaveStateError>([&] { make()->load_state(damaged); }, "un état coupé est refusé");
}

} // namespace

int main() {
    try {
        it_replaces_the_controller();
        modes_and_checksums();
        resetting_the_channel_forgets_the_mode();
        dictionary_is_read();
        japanese_dictionary_is_read();
        mask_chooses_the_words();
        a_spoken_word_is_recognized();
        only_the_closest_words_count();
        the_microphone_can_be_closed();
        noise_is_refused();
        a_noisy_room_is_reported();
        a_word_can_be_chosen_by_hand();
        state_keeps_the_conversation();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
