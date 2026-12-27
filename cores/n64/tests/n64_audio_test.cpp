#include "apu/audio_output.hpp"
#include "check.hpp"
#include "ravenemu/binary_io.hpp"
#include "ravenemu/state_archive.hpp"
#include "test_program.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <numbers>
#include <vector>

// Le son, ramené à 48 000 échantillons par seconde quelle que soit la cadence du
// jeu.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

constexpr std::uint32_t video_clock = 48'681'812;
using Frame = AudioOutput::Frame;

Cycles duration(std::size_t frames, std::uint32_t period) { return static_cast<Cycles>(frames) * period * cpu_frequency / video_clock; }

std::vector<Frame> sine(std::size_t count, double frequency, std::uint32_t period, std::size_t first = 0) {
    std::vector<Frame> frames(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double time = static_cast<double>(first + i) * period / video_clock;
        const auto value = static_cast<std::int16_t>(std::lround(20'000.0 * std::sin(2.0 * std::numbers::pi * frequency * time)));
        frames[i] = {value, static_cast<std::int16_t>(-value)};
    }
    return frames;
}

void output_has_a_fixed_rate() {
    AudioOutput output{video_clock};
    output.advance(cpu_frequency);
    auto samples = output.take();
    check(samples.size() == 2 * 48'000, "une seconde de silence");
    check(std::ranges::all_of(samples, [](std::int16_t sample) { return sample == 0; }), "vraiment muette");
    std::size_t total = 0;
    for (int field = 1; field <= 60; ++field) {
        output.advance(cpu_frequency + cpu_frequency * static_cast<Cycles>(field) / 60);
        total += output.take().size();
    }
    check(total == 2 * 48'000, "par petits morceaux, le compte reste exact");
}

// Une sinusoïde coupée en tampons doit ressortir d'un seul tenant.
void buffers_join_without_a_seam() {
    constexpr std::uint32_t period = video_clock / 32'000;
    constexpr double frequency = 440.0;
    constexpr std::size_t length = 533;
    AudioOutput output{video_clock};
    Cycles date = 1000;
    for (std::size_t buffer = 0; buffer < 30; ++buffer) {
        const auto end = date + duration(length, period);
        output.start(date, end, period, sine(length, frequency, period, buffer * length));
        date = end;
    }
    output.advance(date);
    const auto samples = output.take();
    // Deux échantillons d'origine de retard, plus la date du premier tampon.
    const double delay = 1000.0 / cpu_frequency + 2.0 * period / video_clock;
    double worst = 0;
    for (std::size_t i = 100; i < samples.size() / 2; ++i) {
        const double expected = 20'000.0 * std::sin(2.0 * std::numbers::pi * frequency * (static_cast<double>(i) / 48'000.0 - delay));
        worst = std::max(worst, std::abs(samples[i * 2] - expected));
        check(std::abs(samples[i * 2] + samples[i * 2 + 1]) <= 4, "les deux côtés restent à leur place");
    }
    check(worst < 60, "moins de 0,3 % d'écart, coutures comprises");
}

void the_end_of_a_buffer_is_silent() {
    constexpr std::uint32_t period = video_clock / 48'000;
    AudioOutput output{video_clock};
    output.start(0, duration(480, period), period, std::vector<Frame>(480, Frame{1000, -1000}));
    output.advance(cpu_frequency / 50);
    const auto samples = output.take();
    check(samples.size() == 2 * 960, "un cinquantième de seconde");
    check(samples[2 * 100] == 1000 && samples[2 * 100 + 1] == -1000, "un niveau constant reste constant");
    check(samples[2 * 500] == 0 && samples[2 * 959] == 0, "puis le silence");
    // Le tampon suivant ne garde rien du son d'avant le silence.
    const Cycles later = cpu_frequency / 50;
    output.start(later, later + duration(480, period), period, std::vector<Frame>(480, Frame{}));
    output.advance(cpu_frequency / 25);
    check(std::ranges::all_of(output.take(), [](std::int16_t sample) { return sample == 0; }), "aucun reste après un silence");
}

void loud_edges_do_not_wrap() {
    constexpr std::uint32_t period = video_clock / 22'050;
    std::vector<Frame> square(400);
    for (std::size_t i = 0; i < square.size(); ++i) square[i] = (i / 8) % 2 == 0 ? Frame{32767, -32768} : Frame{-32768, 32767};
    AudioOutput output{video_clock};
    output.start(0, duration(square.size(), period), period, square);
    output.advance(duration(square.size(), period));
    const auto samples = output.take();
    // Le dépassement de la courbe est borné, il ne change pas de signe.
    std::size_t jumps = 0;
    for (std::size_t i = 2; i < samples.size(); i += 2) jumps += std::abs(samples[i] - samples[i - 2]) > 60'000 ? 1U : 0U;
    check(jumps == 0, "aucun saut d'un extrême à l'autre");
}

void a_silent_host_does_not_pile_up_sound() {
    AudioOutput output{video_clock};
    for (Cycles second = 1; second <= 20; ++second) output.advance(cpu_frequency * second);
    check(output.take().size() <= 2U * 2U * 3U * 48'000U, "quelques secondes au plus");
    output.advance(cpu_frequency * 21);
    check(output.take().size() == 2 * 48'000, "puis tout reprend normalement");
}

void the_console_plays_its_memory() {
    Machine machine{build_rom()};
    for (std::uint32_t i = 0; i < 640; ++i) machine.rdram().write<std::uint32_t>(0x2000 + i * 4, 0x1234FEDC);
    auto& bus = machine.bus();
    bus.write<std::uint32_t>(0x04500008, 1);
    bus.write<std::uint32_t>(0x04500010, video_clock / 32'000 - 1);
    bus.write<std::uint32_t>(0x04500000, 0x2000);
    bus.write<std::uint32_t>(0x04500004, 640 * 4); // un cinquantième de seconde
    machine.run_field();
    const auto samples = machine.take_samples();
    check(std::abs(static_cast<int>(samples.size()) - 2 * 48'000 / 60) < 40, "une trame de son");
    check(samples[400] == 0x1234 && samples[401] == static_cast<std::int16_t>(0xFEDC), "gauche puis droite");
    check(samples.back() == static_cast<std::int16_t>(0xFEDC), "encore en train de jouer à la fin de la trame");
    machine.run_field();
    check(machine.take_samples().back() == 0, "puis le silence");

    // Deux tampons à la suite : le second commence là où finit le premier, même
    // si la console s'en aperçoit quelques cycles plus tard.
    bus.write<std::uint32_t>(0x04500004, 200 * 4);
    bus.write<std::uint32_t>(0x04500004, 440 * 4);
    machine.run_field();
    const auto joined = machine.take_samples();
    check(std::all_of(joined.begin() + 10, joined.end(), [](std::int16_t sample) { return sample == 0x1234 || sample == static_cast<std::int16_t>(0xFEDC); }),
          "aucun trou entre les deux");
    machine.run_field();
    static_cast<void>(machine.take_samples());

    bus.write<std::uint32_t>(0x04500008, 0);
    bus.write<std::uint32_t>(0x04500004, 640 * 4);
    machine.run_field();
    check(std::ranges::all_of(machine.take_samples(), [](std::int16_t sample) { return sample == 0; }), "copie arrêtée : rien ne sort");
}

// Un état pris juste après le début d'un tampon garde aussi la fin du précédent.
void a_restored_output_goes_on() {
    constexpr std::uint32_t period = video_clock / 32'000;
    AudioOutput output{video_clock};
    const auto first = duration(300, period);
    output.start(0, first, period, sine(300, 440.0, period));
    output.start(first, first + duration(300, period), period, sine(300, 440.0, period, 300));
    static_cast<void>(output.take());

    ravenemu::detail::BinaryWriter out;
    ravenemu::state::Writer writer{out};
    output.serialize(writer);
    const auto bytes = std::move(out).take();
    ravenemu::detail::BinaryReader in{bytes};
    ravenemu::state::Reader reader{in};
    AudioOutput restored{video_clock};
    restored.serialize(reader);
    for (auto* it : {&output, &restored}) it->advance(first * 2);
    const auto samples = output.take();
    check(!samples.empty() && samples[2] != 0 && samples == restored.take(), "même son après la relecture");
}

} // namespace

int main() {
    try {
        output_has_a_fixed_rate();
        buffers_join_without_a_seam();
        the_end_of_a_buffer_is_silent();
        loud_edges_do_not_wrap();
        a_silent_host_does_not_pile_up_sound();
        the_console_plays_its_memory();
        a_restored_output_goes_on();
    } catch (const std::exception& error) {
        std::cerr << "n64_audio_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
