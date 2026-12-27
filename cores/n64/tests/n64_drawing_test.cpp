#include "check.hpp"
#include "display_list.hpp"
#include "signal_program.hpp"

#include <ravenemu/state_archive.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <iostream>
#include <random>
#include <utility>
#include <vector>

// Le dessin sur un autre fil : la mémoire le fait attendre là où il faut, et
// seulement là.

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

namespace {

constexpr std::uint32_t block = DrawingClaims::block_size;
constexpr std::uint32_t image = 0x100000;
constexpr std::uint32_t depth = 0x140000;
constexpr std::uint32_t texture = 0x180000;
constexpr std::uint32_t list = 0x3000;
constexpr unsigned width = 320;
constexpr unsigned height = 200;

// Finit les tracés quand on les attend, et retient jusqu'où.
struct Waiter final : DrawingWaiter {
    DrawingRank finished = 0;
    unsigned waits = 0;
    DrawingRank wait_for(DrawingRank rank) noexcept override {
        if (rank > finished) ++waits;
        return finished = std::max(finished, rank);
    }
};

void accesses_wait_for_what_touches_them() {
    Rdram ram{Rdram::standard_size};
    Waiter waiter;
    ram.claims().set_waiter(&waiter);
    ram.claims().claim(4 * block + 8, block, true, 10);  // blocs 4 et 5, écrits
    ram.claims().claim(8 * block, block, false, 20);     // bloc 8, lu
    ram.write<std::uint32_t>(3 * block, 1);
    static_cast<void>(ram.read<std::uint32_t>(6 * block));
    static_cast<void>(ram.read<std::uint32_t>(8 * block));
    check(waiter.waits == 0, "les autres blocs sont libres, et lire ce qu'un tracé lit aussi");
    static_cast<void>(ram.read<std::uint8_t>(6 * block - 1));
    check(waiter.finished == 10, "lire attend celui qui écrit");
    ram.write<std::uint8_t>(9 * block - 1, 1);
    check(waiter.finished == 20 && waiter.waits == 2, "écrire attend celui qui lit");

    std::array<std::uint8_t, 4 * block> bytes{};
    ram.claims().claim(8 * block, 1, true, 30);
    ram.copy_out(4 * block, bytes);
    check(waiter.finished == 20, "un DMA qui s'arrête avant n'attend pas");
    ram.copy_out(5 * block + 1, bytes);
    check(waiter.finished == 30, "un DMA attend tous les blocs qu'il touche");
    ram.claims().claim(12 * block, 1, false, 40);
    ram.copy_in(9 * block + 1, bytes);
    check(waiter.finished == 40, "et ceux qu'il écrit");
    static_cast<void>(ram.hidden(12 * block));
    ram.claims().claim(12 * block, 1, true, 50);
    static_cast<void>(ram.hidden(12 * block));
    check(waiter.finished == 50, "les bits cachés attendent comme le reste");
    ram.claims().claim(0xFFFFFF, 2, true, 60);
    ram.write<std::uint8_t>(0xFFFFFF, 1);
    check(waiter.finished == 50, "au-delà de la mémoire, rien");
    static_cast<void>(ram.read<std::uint8_t>(0));
    check(waiter.finished == 60, "une image se replie après 16 Mio");
    ram.claims().claim(0, 1, false, 70);
    static_cast<void>(ram.bytes());
    check(waiter.finished == 70, "toute la mémoire attend tout");
}

void changes_are_seen_once_and_settled() {
    Rdram ram{Rdram::standard_size};
    Waiter waiter;
    ram.claims().set_waiter(&waiter);
    const auto changes = [&ram] {
        std::vector<std::size_t> seen;
        ram.visit_changes([&seen](std::size_t address, std::span<const std::uint8_t> bytes) {
            check(bytes.size() == block, "un bloc entier");
            seen.push_back(address / block);
        });
        return seen;
    };
    check(changes().size() == ram.size() / block && changes().empty(), "tout d'abord, puis plus rien");
    ram.write<std::uint16_t>(3 * block + 6, 1);
    ram.copy_in(7 * block + 8, std::array<std::uint8_t, block>{});
    check(changes() == std::vector<std::size_t>{3, 7, 8}, "les écritures et les DMA");
    ram.claims().claim(5 * block, 1, true, 10);
    ram.claims().claim(6 * block, 1, false, 20);
    check(changes().empty() && waiter.waits == 0, "un bloc où l'on dessine attend, sans faire attendre");
    waiter.finished = 10;
    check(changes() == std::vector<std::size_t>{5}, "puis vient, le tracé fini");
}

// Des tracés au hasard, et une machine qui touche à la mémoire entre eux.
struct Scene {
    SignalBench bench;
    std::mt19937 generator{1234};

    explicit Scene(bool threaded) {
        bench.display.set_threaded(threaded);
        for (std::uint32_t at = 0; at < 0x4000; at += 4) bench.ram.write<std::uint32_t>(texture + at, random());
    }
    std::uint32_t random() { return static_cast<std::uint32_t>(generator()); }
    unsigned below(unsigned limit) { return random() % limit; }
    void give(const rdp::List& words) {
        for (std::uint32_t at = 0; at < words.size(); ++at) bench.ram.write<std::uint64_t>(list + at * 8U, words[at]);
        bench.display.write(0x04100000, list);
        bench.display.write(0x04100004, list + static_cast<std::uint32_t>(words.size()) * 8U);
    }
    void wait() {
        while (bench.scheduler.next() != Scheduler::never) {
            bench.scheduler.now = std::max(bench.scheduler.now, bench.scheduler.next());
            bench.scheduler.dispatch([this](Event) { bench.display.advance(); });
        }
    }
    void prepare() {
        give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, width, image), rdp::depth_image(depth),
              rdp::scissor(0, 0, width * 4, height * 4), rdp::environment_color(0x80402060), rdp::show(rdp::shade),
              rdp::tile(TexelFormat::rgba, TexelSize::bits16, 8, 0, 0, 0, {.mask = 5}, {.mask = 5}), rdp::tile_size(0, 0, 124, 124)});
        wait();
    }
    rdp::List shapes() {
        rdp::List words;
        for (unsigned i = 0; i < 6; ++i) {
            const unsigned left = below(width * 2), top = below(height * 2);
            const auto add = [&words](const rdp::List& more) { words.insert(words.end(), more.begin(), more.end()); };
            switch (below(3)) {
            case 0:
                add({rdp::command(0x27), rdp::modes(rdp::fill_mode), rdp::fill_color(random()),
                     rdp::rectangle(left, top, left + 400, top + 200)});
                break;
            case 1:
                add({rdp::command(0x27), rdp::modes(rdp::color_texture | rdp::filtered), rdp::show(rdp::texel0),
                     rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 32, texture + below(4) * 0x800U), rdp::load_tile(0, 0, 124, 124)});
                add(rdp::textured_rectangle(left, top, left + 500, top + 300, below(32), below(32), 0.7, 1.3));
                break;
            default: {
                Primitive it;
                it.shaded = it.has_depth = true;
                it.top = static_cast<std::int32_t>(top);
                it.middle = it.top + static_cast<std::int32_t>(below(300));
                it.bottom = it.middle + static_cast<std::int32_t>(below(300));
                it.major_on_left = true;
                it.major = {rdp::fixed(left / 4.0), rdp::fixed(0.1)};
                it.upper = {rdp::fixed(left / 4.0), rdp::fixed(1.5)};
                it.lower = {rdp::fixed(left / 4.0 + 90), rdp::fixed(-0.5)};
                for (auto& channel : it.shade) channel = {rdp::fixed(below(255)), rdp::fixed(0.5), rdp::fixed(0.1), rdp::fixed(0.2)};
                it.depth = {rdp::fixed(below(30000)), rdp::fixed(3), rdp::fixed(1), rdp::fixed(2)};
                add({rdp::command(0x27), rdp::modes(rdp::depth_compare | rdp::depth_update | rdp::image_read | rdp::anti_alias), rdp::show(rdp::shade)});
                add(rdp::triangle(it));
            }
            }
        }
        words.push_back(rdp::full_sync);
        return words;
    }
    // La machine se sert de l'image et des textures dès que la liste est lue,
    // sans attendre le RDP.
    std::uint32_t meddle() {
        std::uint32_t sum = 0;
        for (unsigned i = 0; i < 20; ++i) {
            sum = sum * 31U + bench.ram.read<std::uint32_t>(image + below(width * height / 2U) * 4U);
            sum = sum * 31U + bench.ram.hidden(depth + below(width * height) * 2U);
            bench.ram.write<std::uint32_t>(texture + below(0x800) * 4U, random());
            bench.ram.write<std::uint32_t>(image + below(width * height / 2U) * 4U, random());
        }
        return sum;
    }
    std::vector<std::uint8_t> state() {
        ravenemu::detail::BinaryWriter out(16U << 20U);
        ravenemu::state::Writer writer{out};
        writer(bench.ram, bench.display);
        return std::move(out).take();
    }
};

void another_thread_changes_nothing() {
    Scene here{false}, there{true};
    here.prepare();
    there.prepare();
    for (unsigned round = 0; round < 60; ++round) {
        here.give(here.shapes());
        there.give(there.shapes());
        check(here.meddle() == there.meddle(), "la mémoire lue en plein dessin est la même");
        // Parfois la liste suivante arrive avant la fin de celle-ci.
        if (round % 4 != 0) {
            here.wait();
            there.wait();
        }
        if (round % 20 == 19) check(here.state() == there.state(), "l'état aussi, tracés en cours compris");
    }
    there.bench.display.set_threaded(false);
    check(here.state() == there.state(), "et rien ne se perd en revenant à un seul fil");
}

} // namespace

int main() {
    try {
        accesses_wait_for_what_touches_them();
        changes_are_seen_once_and_settled();
        another_thread_changes_nothing();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RDP sur un autre fil : OK\n";
    return 0;
}
