#include "check.hpp"
#include "display_list.hpp"
#include "signal_program.hpp"

#include <algorithm>
#include <exception>
#include <iostream>

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

namespace {

constexpr std::uint32_t start = 0x04100000;
constexpr std::uint32_t end = 0x04100004;
constexpr std::uint32_t current = 0x04100008;
constexpr std::uint32_t status = 0x0410000C;

constexpr std::uint32_t use_signal_memory = 0x002;
constexpr std::uint32_t unfreeze = 0x004;
constexpr std::uint32_t freeze = 0x008;
constexpr std::uint32_t pipe_busy = 0x020;
constexpr std::uint32_t command_busy = 0x040;
constexpr std::uint32_t reading = 0x100;
constexpr std::uint32_t end_valid = 0x200;
constexpr std::uint32_t start_valid = 0x400;

constexpr std::uint32_t image = 0x100000;
constexpr std::uint32_t list = 0x2000;

// Les registres du RDP, et le temps qui passe quand on le demande.
struct Registers {
    SignalBench bench;
    DisplayProcessor& display = bench.display;

    Registers() {
        bench.interrupts.write(0x0430000C, 0x800); // interruption du RDP
        run({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, 32, image), rdp::scissor(0, 0, 128, 64), rdp::modes(rdp::fill_mode)});
    }
    void put(std::uint32_t at, std::initializer_list<rdp::Word> words) {
        for (const auto word : words) {
            bench.ram.write<std::uint64_t>(at, word);
            at += 8;
        }
    }
    void run(std::initializer_list<rdp::Word> words) {
        put(0x3000, words);
        give(0x3000, words.size());
        wait(1'000'000);
    }
    void give(std::uint32_t at, std::size_t words) {
        display.write(start, at);
        display.write(end, at + static_cast<std::uint32_t>(words) * 8U);
    }
    // Laisse passer du temps, en servant les événements du RDP.
    void wait(Cycles cycles) {
        const Cycles until = bench.scheduler.now + cycles;
        while (bench.scheduler.next() <= until) {
            bench.scheduler.now = std::max(bench.scheduler.now, bench.scheduler.next());
            bench.scheduler.dispatch([this](Event event) {
                check(event == Event::display_processor, "seul le RDP a quelque chose à faire");
                display.advance();
            });
        }
        bench.scheduler.now = until;
    }
    [[nodiscard]] std::uint16_t point(std::uint32_t x) const { return bench.ram.read<std::uint16_t>(image + x * 2U); }
    [[nodiscard]] bool interrupted() const { return bench.pins.pending != 0; }
};

constexpr rdp::Word point_at(unsigned x) { return rdp::rectangle(x * 4U, 0, x * 4U, 0); }

void lists_run_between_two_addresses() {
    Registers it;
    it.put(list, {rdp::fill_color(0xAAAAAAAA), point_at(0), point_at(1), point_at(2)});
    it.display.write(start, 0xFF000000U | list | 7U);
    check(it.display.read(start) == list && (it.display.read(status) & start_valid) != 0, "START : 24 bits, multiple de huit");
    it.display.write(start, 0x5000);
    check(it.display.read(start) == list, "un second START est ignoré avant END");
    check(it.point(0) == 0, "rien ne part avant END");
    it.display.write(end, list + 16);
    it.wait(1000);
    check((it.display.read(status) & (start_valid | end_valid)) == 0, "les deux ont servi");
    check(it.point(0) == 0xAAAA && it.point(1) == 0 && it.display.read(current) == list + 16, "jusqu'à END, exclu");
    it.display.write(end, list + 32);
    it.wait(1000);
    check(it.point(2) == 0xAAAA && it.display.read(current) == list + 32, "réécrire END seul allonge la liste");
}

void commands_can_arrive_in_pieces() {
    Registers it;
    Primitive shape;
    shape.middle = shape.bottom = 4;
    shape.upper = {rdp::fixed(4), 0};
    const auto words = rdp::triangle(shape);
    for (std::size_t i = 0; i < words.size(); ++i) it.bench.ram.write<std::uint64_t>(list + static_cast<std::uint32_t>(i) * 8U, words[i]);
    it.run({rdp::fill_color(0xBBBBBBBB)});
    it.give(list, 2);
    it.wait(1000);
    check(it.point(0) == 0, "un triangle incomplet attend");
    it.display.write(end, list + static_cast<std::uint32_t>(words.size()) * 8U);
    it.wait(1000);
    check(it.point(0) == 0xBBBB, "sa suite le termine");
}

// Le RDP lit ses commandes en avance : un programme peut réécrire une courte
// liste aussitôt donnée.
void short_lists_are_read_at_once() {
    Registers it;
    it.display.write(status, freeze);
    it.put(list, {rdp::fill_color(0x11111111), point_at(0)});
    it.give(list, 2);
    it.put(list, {rdp::fill_color(0x22222222), point_at(1)});
    it.give(list, 2);
    check(it.point(0) == 0 && it.point(1) == 0, "gelé, il n'exécute rien");
    it.display.write(status, unfreeze);
    it.wait(1000);
    check(it.point(0) == 0x1111 && it.point(1) == 0x2222, "les deux versions de la liste ont servi");
}

void only_one_list_waits() {
    Registers it;
    it.display.write(status, freeze);
    for (std::uint32_t word = 0; word < 300; ++word) it.put(list + word * 8U, {word == 0 ? rdp::fill_color(0x33333333) : point_at(word == 299 ? 9 : 0)});
    it.put(0x4000, {rdp::fill_color(0x44444444), point_at(5)});
    it.give(list, 300);
    check(it.display.read(current) == list + 240, "gelé, il lit tout de même 240 octets");
    check((it.display.read(status) & reading) != 0 && (it.display.read(status) & end_valid) == 0, "liste en cours de lecture");
    it.give(0x4000, 2);
    check((it.display.read(status) & (start_valid | end_valid)) == (start_valid | end_valid), "la seconde attend son tour");
    check(it.display.read(end) == list + 2400, "sans déranger la première");
    it.display.write(status, unfreeze);
    it.wait(1'000'000);
    check(it.point(9) == 0x3333 && it.point(5) == 0x4444, "les deux s'exécutent, dans l'ordre");
    check(it.display.read(current) == 0x4010 && (it.display.read(status) & (reading | start_valid | end_valid)) == 0, "tout est lu");
}

void lists_can_come_from_signal_memory() {
    Registers it;
    const rdp::Word words[] = {rdp::fill_color(0x55555555), point_at(3)};
    for (std::uint32_t i = 0; i < 2; ++i) { // à cheval sur la fin de la DMEM
        const std::uint32_t at = (0xFF8 + i * 8U) & 0xFFFU;
        it.bench.set_data(at, static_cast<std::uint32_t>(words[i] >> 32U));
        it.bench.set_data(at + 4, static_cast<std::uint32_t>(words[i]));
    }
    it.display.write(status, use_signal_memory);
    it.give(0xFF8, 2);
    it.wait(1000);
    check((it.display.read(status) & 1U) != 0 && it.point(3) == 0x5555, "liste prise dans la DMEM");
}

void full_sync_waits_for_the_drawing() {
    Registers it;
    check(!it.interrupted(), "aucune interruption sans SYNC_FULL");
    it.put(list, {rdp::fill_color(0x66666666), rdp::rectangle(0, 0, 124, 60), rdp::full_sync, point_at(0)});
    it.give(list, 3);
    check((it.display.read(status) & (pipe_busy | command_busy)) == (pipe_busy | command_busy) && !it.interrupted(), "le tracé prend du temps");
    it.wait(100);
    check(!it.interrupted(), "cent cycles n'y suffisent pas");
    it.wait(2000); // 32 x 16 points, quatre par cycle du RCP
    check(it.interrupted() && (it.display.read(status) & (pipe_busy | command_busy)) == 0, "fini : interruption et circuit au repos");
}

} // namespace

int main() {
    try {
        lists_run_between_two_addresses();
        commands_can_arrive_in_pieces();
        short_lists_are_read_at_once();
        only_one_list_waits();
        lists_can_come_from_signal_memory();
        full_sync_waits_for_the_drawing();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RDP, registres et listes : OK\n";
    return 0;
}
