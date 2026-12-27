#include "check.hpp"
#include "cartridge/real_time_clock.hpp"
#include "machine/machine.hpp"
#include "ravenemu/core.hpp"
#include "test_rom.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <iostream>
#include <vector>

// L'horloge d'une cartouche : dates, protocole, arrêt, protections, et ce qui en
// reste quand la console est éteinte.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

using Bytes = std::vector<std::uint8_t>;

// Le 31 décembre 1999 à 23 h 59 min 50 s, un vendredi.
constexpr Seconds end_of_1999 = 946'684'790;

struct Cartridge {
    SaveData save;
    Scheduler scheduler;
    WallClock wall_clock{scheduler};
    RealTimeClock clock{save.clock(), wall_clock, true};

    explicit Cartridge(Seconds seconds = end_of_1999) { wall_clock.set(seconds); }

    void wait(unsigned seconds) { scheduler.now += seconds * cpu_frequency; }
    Bytes send(const Bytes& sent) {
        const auto reply = clock.answer(sent);
        return {reply.view().begin(), reply.view().end()};
    }
    Bytes read(std::uint8_t block) { return send({0x07, block}); }
    Bytes write(std::uint8_t block, const Bytes& data) {
        Bytes sent{0x08, block};
        sent.insert(sent.end(), data.begin(), data.end());
        return send(sent);
    }
};

void dates_go_both_ways() {
    const auto date = to_date(end_of_1999);
    check(date.year == 1999 && date.month == 12 && date.day == 31 && date.hour == 23 && date.minute == 59 && date.second == 50, "date lue");
    check(to_seconds(date) == end_of_1999 && weekday(end_of_1999) == 5, "et relue, un vendredi");
    check(to_date(-1).year == 1969 && to_date(-1).second == 59, "avant 1970");
    check(to_seconds({.year = 2000, .month = 2, .day = 29}).has_value() && !to_seconds({.year = 1900, .month = 2, .day = 29}), "années bissextiles");
    check(!to_seconds({.month = 13}) && !to_seconds({.month = 0}) && !to_seconds({.day = 0}) && !to_seconds({.hour = 24}) && !to_seconds({.minute = 60}) &&
              !to_seconds({.second = 60}),
          "dates impossibles");
    check(to_bcd(59) == 0x59 && from_bcd(0x59) == 59 && to_bcd(7) == 0x07, "décimal codé en binaire");
}

void the_clock_tells_the_time() {
    Cartridge cartridge;
    check(cartridge.send({0x06}) == Bytes{0x00, 0x10, 0x00}, "une horloge en marche");
    check(cartridge.read(0) == Bytes{0x03, 0, 0, 0, 0, 0, 0, 0, 0x00}, "protégée");
    check(cartridge.read(2) == Bytes{0x50, 0x59, 0xA3, 0x31, 0x05, 0x12, 0x99, 0x00, 0x00}, "l'heure de l'hôte");
    cartridge.wait(10);
    check(cartridge.read(2) == Bytes{0x00, 0x00, 0x80, 0x01, 0x06, 0x01, 0x00, 0x01, 0x00}, "l'an 2000 : un siècle de plus");
    check(cartridge.read(3) == Bytes(9, 0), "aucun autre bloc");
    check(cartridge.send({0x07}).empty() && cartridge.write(2, Bytes(7)).empty() && cartridge.send({0x05, 0}).empty(), "commandes incomplètes ou inconnues");
}

void the_game_sets_the_time() {
    Cartridge cartridge;
    // 14 avril 2001, 12 h 34 min 56 s, un samedi ; le jour de la semaine envoyé est faux.
    const Bytes spring{0x56, 0x34, 0x92, 0x14, 0x01, 0x04, 0x01, 0x01};
    static_cast<void>(cartridge.write(2, spring));
    check(cartridge.read(2)[7] == 0x00, "protégée : rien ne change");
    static_cast<void>(cartridge.write(1, {1, 2, 3, 4, 5, 6, 7, 8}));
    check(cartridge.read(1) == Bytes(9, 0), "la mémoire non plus");

    check(cartridge.write(0, {0x00, 0x04, 0, 0, 9, 8, 7, 6}) == Bytes{0x80}, "arrêtée");
    check(cartridge.send({0x06})[2] == 0x80, "elle le dit");
    cartridge.wait(5);
    check(cartridge.read(2) == Bytes{0x50, 0x59, 0xA3, 0x31, 0x05, 0x12, 0x99, 0x00, 0x80}, "et ne bouge plus");
    check(cartridge.write(2, spring) == Bytes{0x80}, "mise à l'heure");
    static_cast<void>(cartridge.write(2, {0x00, 0x00, 0x80, 0x31, 0x00, 0x02, 0x01, 0x01}));
    check(cartridge.read(2) == Bytes{0x56, 0x34, 0x92, 0x14, 0x06, 0x04, 0x01, 0x01, 0x80}, "le 31 février est ignoré ; le jour de la semaine est le vrai");
    static_cast<void>(cartridge.write(1, {1, 2, 3, 4, 5, 6, 7, 8}));
    cartridge.wait(100);
    check(cartridge.write(0, {0x03, 0x00, 0, 0, 9, 8, 7, 6}) == Bytes{0x00}, "remise en marche");
    cartridge.wait(4);
    check(cartridge.read(2)[0] == 0x00 && cartridge.read(2)[1] == 0x35, "elle reprend où elle était");
    check(cartridge.read(1) == Bytes{1, 2, 3, 4, 5, 6, 7, 8, 0} && cartridge.read(0) == Bytes{0x03, 0, 0, 0, 9, 8, 7, 6, 0}, "mémoire et réglage gardés");

    // Mise à l'heure sans l'arrêter.
    static_cast<void>(cartridge.write(0, Bytes(8, 0)));
    static_cast<void>(cartridge.write(2, spring));
    cartridge.wait(1);
    check(cartridge.read(2)[0] == 0x57, "en marche aussi");
}

void time_passes_while_the_console_is_off() {
    Cartridge before;
    static_cast<void>(before.write(0, Bytes(8, 0)));
    static_cast<void>(before.write(2, {0x00, 0x00, 0x80, 0x01, 0x00, 0x01, 0x80, 0x00})); // 1er janvier 1980
    Cartridge after{end_of_1999 + 86'400 + 5};
    std::ranges::copy(before.save.bytes(), after.save.bytes().begin());
    check(after.read(2) == Bytes{0x05, 0x00, 0x80, 0x02, 0x03, 0x01, 0x80, 0x00, 0x00}, "un jour et cinq secondes plus tard");
    std::ranges::fill(after.save.clock(), std::uint8_t{0xFF});
    after.save.clock()[1] = 0x00;
    after.save.clock()[16] = 0x7F;
    check(after.read(2)[7] == 0x91, "un fichier abîmé ne mène pas au-delà de neuf mille ans");
}

// Ce que la PIF répond sur le canal de la cartouche.
Bytes ask(Machine& machine, const Bytes& sent, std::uint8_t expected) {
    std::array<std::uint32_t, 16> words{};
    Bytes block{0, 0, 0, 0, static_cast<std::uint8_t>(sent.size()), expected};
    block.insert(block.end(), sent.begin(), sent.end());
    const auto answer = block.size();
    block.resize(answer + expected);
    block.push_back(0xFE);
    block.resize(64);
    block[63] = 1;
    for (std::size_t i = 0; i < 64; ++i) words[i / 4] |= static_cast<std::uint32_t>(block[i]) << (24U - 8U * (i % 4));
    for (std::size_t i = 0; i < 16; ++i) machine.rdram().write<std::uint32_t>(static_cast<std::uint32_t>(0x1000 + 4 * i), words[i]);
    machine.bus().write<std::uint32_t>(0x04800000, 0x1000);
    machine.bus().write<std::uint32_t>(0x04800010, 0x1FC007C0);
    machine.run_field();
    machine.bus().write<std::uint32_t>(0x04800004, 0x1FC007C0);
    machine.run_field();
    Bytes reply{machine.rdram().read<std::uint8_t>(0x1005)};
    for (std::size_t i = 0; i < expected; ++i) reply.push_back(machine.rdram().read<std::uint8_t>(static_cast<std::uint32_t>(0x1000 + answer + i)));
    return reply;
}

void only_some_cartridges_have_one() {
    auto image = build_rom();
    Machine plain{image};
    check(ask(plain, {0x06}, 3)[0] == 0x83, "pas d'horloge, pas de réponse");
    image[0x3C] = 'A';
    image[0x3D] = 'F';
    Machine forest{image};
    forest.set_time(end_of_1999);
    check(ask(forest, {0x06}, 3) == Bytes{3, 0x00, 0x10, 0x00}, "Dōbutsu no Mori en a une");
    check(ask(forest, {0x07, 2}, 9) == Bytes{9, 0x50, 0x59, 0xA3, 0x31, 0x05, 0x12, 0x99, 0x00, 0x00}, "à l'heure de l'hôte");
    image[0x3C] = 'E';
    image[0x3D] = 'D';
    image[0x3F] = 0x50;
    check(!has_real_time_clock(Rom{image}), "un jeu amateur sans horloge");
    image[0x3F] = 0x51;
    check(has_real_time_clock(Rom{image}), "et avec");
}

void states_keep_the_time() {
    auto image = build_rom();
    image[0x3C] = 'A';
    image[0x3D] = 'F';
    Machine machine{image};
    machine.set_time(end_of_1999);
    machine.run_field();
    const auto state = machine.save_state();
    Machine other{image};
    other.set_time(0);
    other.load_state(state);
    check(ask(other, {0x07, 2}, 9)[7] == 0x99, "l'heure revient avec l'état");
    other.set_time(end_of_1999 + 10);
    check(ask(other, {0x07, 2}, 9)[8] == 0x01, "l'hôte peut la remettre");
}

} // namespace

int main() {
    try {
        dates_go_both_ways();
        the_clock_tells_the_time();
        the_game_sets_the_time();
        time_passes_while_the_console_is_off();
        only_some_cartridges_have_one();
        states_keep_the_time();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Horloge de cartouche : tous les tests passent\n";
    return 0;
}
