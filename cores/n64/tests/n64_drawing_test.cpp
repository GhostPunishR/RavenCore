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

// Le dessin sur un ou deux autres fils : la mémoire les attend là où il faut, et
// seulement là ; à deux, ils se retrouvent où leurs lignes se croisent.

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

// Ce que deux fils doivent faire de chaque commande.
struct Partition {
    DrawingForecast forecast;
    DrawingPartition partition{Rdram::standard_size};

    DrawingOrder give(const rdp::List& words) {
        DrawingOrder order;
        for (std::size_t at = 0; at < words.size(); at += command_length(words[at])) {
            const auto command = CommandWords{words}.subspan(at, command_length(words[at]));
            static_cast<void>(forecast.follow(command));
            order = partition.follow(forecast);
        }
        return order; // de la dernière
    }
    void prepare(std::uint32_t color, std::uint32_t depths, unsigned mode_bits = 0) {
        give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, width, color), rdp::depth_image(depths), rdp::scissor(0, 0, width * 4, height * 4),
              rdp::modes(rdp::depth_update | rdp::use_primitive_depth | mode_bits), rdp::show(rdp::primitive),
              rdp::tile(TexelFormat::rgba, TexelSize::bits16, 8, 0), rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 32, texture)});
        give({rdp::rectangle(0, 0, 40, 40)}); // la première figure d'une image est toujours une rencontre
    }
};
constexpr bool together(DrawingOrder order) { return !order.meeting && !order.alone; }
constexpr bool met(DrawingOrder order) { return order.meeting && !order.alone; }

void two_threads_meet_where_lines_cross() {
    const rdp::Word figure = rdp::rectangle(0, 0, 200, 200);
    const rdp::Word load = rdp::load_tile(0, 0, 124, 124);
    Partition here;
    here.prepare(image, depth);
    check(together(here.give({figure})) && together(here.give({load})) && together(here.give({figure})), "rien ne se croise");
    check(together(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, width, image), figure})), "ni pour la même image, redonnée");
    check(met(here.give({rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 32, image), load})), "une texture prise dans l'image attend ses lignes");
    check(together(here.give({load})), "une seule fois");
    check(met(here.give({figure})), "et l'image attend qu'elle soit lue");
    check(together(here.give({rdp::rectangle(4, 4, 8, 8)})), "une seule fois aussi");
    check(met(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, width, image + 0x100), figure})), "une autre image");
    check(met(here.give({rdp::depth_image(depth + 0x100), figure})), "d'autres profondeurs");
    check(together(here.give({rdp::rectangle(0, 900, 100, 1000)})), "hors du cadre, rien n'est tracé");
}

void one_thread_draws_what_mixes_lines() {
    const rdp::Word figure = rdp::rectangle(0, 0, 200, 200);
    const auto alone = [](DrawingOrder order) { return order.meeting && order.alone; };
    Partition here;
    here.prepare(image, depth);
    check(alone(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, 40, image), figure})), "une ligne plus longue que l'image");
    check(met(here.give({rdp::rectangle(0, 0, 100, 100)})), "le reste reprend à deux, une fois celle-ci finie");
    check(together(here.give({rdp::rectangle(0, 0, 100, 100)})), "puis sans attendre");
    check(alone(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits8, width + 1, image), figure})), "deux lignes dans la même paire d'octets");
    check(met(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits8, width, image), figure})), "mais pas à largeur paire");
    check(alone(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits4, width, image), figure})), "deux points dans le même octet");
    check(alone(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, width, depth), figure})), "l'image sur ses profondeurs");
    here.prepare(image, depth);
    check(alone(here.give({rdp::show(rdp::combined), figure})), "un point qui reprend la couleur du précédent");
    check(met(here.give({rdp::show(rdp::primitive), figure})), "mais pas les autres réglages");
    check(together(here.give({rdp::modes(rdp::two_cycles), rdp::combine({.d = rdp::primitive}, {}, {.d = rdp::combined}, {}), figure})),
          "ni le second cycle, qui reprend le premier");
    check(alone(here.give({rdp::color_image(TexelFormat::rgba, TexelSize::bits16, width, 0xFFFF00), figure})), "une image qui se replie");
}

// Des tracés au hasard, et une machine qui touche à la mémoire entre eux.
struct Scene {
    SignalBench bench;
    std::mt19937 generator{1234};

    explicit Scene(unsigned threads) {
        bench.display.set_drawing_threads(threads);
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
    // Une cible, presque toujours la même ; sinon une où les lignes se croisent.
    rdp::List target() {
        struct Target {
            TexelSize size;
            std::uint32_t width, right, color, depth;
        };
        static constexpr std::array<Target, 9> targets{{
            {TexelSize::bits16, 60, width, image, depth},          // figures plus larges que l'image
            {TexelSize::bits16, width, width, image + 640, depth}, // une ligne plus bas
            {TexelSize::bits16, width, width, image, image + 640}, // les profondeurs d'une ligne sur l'image de la suivante
            {TexelSize::bits16, 159, 159, image, depth},
            {TexelSize::bits8, 161, 161, image, depth},
            {TexelSize::bits8, width, width, image, depth},
            {TexelSize::bits32, width, width, image, depth},
            {TexelSize::bits16, width, width, texture, depth},
            {TexelSize::bits16, width, width, image, depth},
        }};
        const Target& it = targets[below(3) == 0 ? below(9) : 8];
        const TexelFormat format = it.size == TexelSize::bits8 ? TexelFormat::indexed : TexelFormat::rgba;
        return {rdp::command(0x27), rdp::color_image(format, it.size, it.width, it.color), rdp::depth_image(it.depth),
                rdp::scissor(0, 0, it.right * 4, height * 4)};
    }
    rdp::List shapes() {
        rdp::List words = target();
        for (unsigned i = 0; i < 6; ++i) {
            const unsigned left = below(3) == 0 ? 0 : below(width * 2), top = below(height * 2);
            const auto add = [&words](const rdp::List& more) { words.insert(words.end(), more.begin(), more.end()); };
            switch (below(5)) {
            case 0:
                add({rdp::command(0x27), rdp::modes(rdp::fill_mode), rdp::fill_color(random()),
                     rdp::rectangle(left, top, left + 700, top + 200)});
                break;
            case 1:
                add({rdp::command(0x27), rdp::modes(rdp::color_texture | rdp::filtered), rdp::show(rdp::texel0),
                     rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, 32, texture + below(4) * 0x800U), rdp::load_tile(0, 0, 124, 124)});
                add(rdp::textured_rectangle(left, top, left + 500, top + 300, below(32), below(32), 0.7, 1.3));
                break;
            case 2: { // une texture prise dans l'image, juste après des lignes impaires : un seul des deux fils les trace
                const unsigned first = below(60);
                add({rdp::command(0x27), rdp::modes(rdp::fill_mode), rdp::fill_color(random())});
                for (unsigned line = first | 1U; line < first + 32; line += 2) add({rdp::rectangle(0, line * 4, 1200, line * 4)});
                add({rdp::command(0x27), rdp::modes(rdp::color_texture | rdp::bayer_dither), rdp::show(rdp::texel0),
                     rdp::texture_image(TexelFormat::rgba, TexelSize::bits16, width, image + first * width * 2U), rdp::load_tile(0, 0, 124, 124)});
                add(rdp::textured_rectangle(left, top, left + 200, top + 200, 0, 0, 1, 1));
                break;
            }
            case 3: // chaque point suit le précédent, et le bruit
                add({rdp::command(0x27), rdp::modes(0), rdp::environment_color(random()), rdp::primitive_color(0xF0F0F0F0),
                     rdp::combine({.a = rdp::environment, .b = rdp::combined, .c = rdp::primitive}, {.d = rdp::one}),
                     rdp::rectangle(left, top, left + 150, top + 90), rdp::command(0x27), rdp::modes(rdp::alpha_compare | 2U),
                     rdp::combine({.a = 7, .b = 15, .c = rdp::environment, .d = 7}, {.d = rdp::environment}),
                     rdp::rectangle(left, top, left + 300, top + 150)});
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
    void restore(std::span<const std::uint8_t> bytes) {
        ravenemu::detail::BinaryReader in(bytes);
        ravenemu::state::Reader reader{in};
        reader(bench.ram, bench.display);
    }
};

void threads_change_nothing(unsigned threads) {
    Scene here{0}, there{threads};
    here.prepare();
    there.prepare();
    for (unsigned round = 0; round < 120; ++round) {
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
    // Changer de nombre de fils, ou revenir à un état, en plein dessin.
    for (const unsigned count : {0U, 2U, 1U, 2U}) {
        here.give(here.shapes());
        there.give(there.shapes());
        there.bench.display.set_drawing_threads(count);
        const auto kept = there.state();
        check(here.state() == kept, "rien ne se perd en changeant de nombre de fils");
        there.give(there.shapes());
        there.restore(kept);
        here.shapes(); // les mêmes tirages des deux côtés
        check(here.state() == there.state(), "ni en revenant à un état");
        here.wait();
        there.wait();
    }
}

// Le premier fil attend peut-être le second quand la console s'éteint.
void threads_stop_while_drawing() {
    for (unsigned round = 0; round < 100; ++round) {
        Scene scene{2};
        scene.prepare();
        for (unsigned skipped = 0; skipped < round % 7; ++skipped) scene.random();
        scene.give(scene.shapes());
    }
}

} // namespace

int main() {
    try {
        accesses_wait_for_what_touches_them();
        changes_are_seen_once_and_settled();
        two_threads_meet_where_lines_cross();
        one_thread_draws_what_mixes_lines();
        threads_change_nothing(1);
        threads_change_nothing(2);
        threads_stop_while_drawing();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "RDP sur un ou deux autres fils : OK\n";
    return 0;
}
