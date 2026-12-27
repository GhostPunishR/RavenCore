#include "check.hpp"
#include "display_list.hpp"
#include "ravenemu/core.hpp"
#include "signal_program.hpp"
#include "test_program.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

// Les états instantanés : une console restaurée continue comme l'originale, et un
// état abîmé est refusé sans rien casser.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::SaveStateError;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t video_registers = 0x04400000;
constexpr std::uint32_t audio_registers = 0x04500000;

// Compte sans fin, à la fois dans un registre et en mémoire, à l'endroit que
// montre l'image et que joue le son.
std::vector<std::uint8_t> counting_rom(char region = 'E') {
    return build_rom({mips::lui(1, 0xA010), mips::ori(3, 0, 0x7FFC), mips::addiu(2, 2, 0x0123), mips::special(0x24, 4, 2, 3), mips::special(0x21, 4, 4, 1),
                      mips::sw(2, 4, 0), mips::beq(0, 0, -5), mips::nop},
                     region);
}

void prepare(Machine& machine, bool interlaced) {
    const auto write = [&](std::uint32_t address, std::uint32_t value) { machine.bus().write<std::uint32_t>(address, value); };
    write(video_registers + 0x04, 0x00100000);
    write(video_registers + 0x08, 320);
    write(video_registers + 0x0C, 0x200);
    write(video_registers + 0x18, interlaced ? 524 : 525);
    write(video_registers + 0x1C, 3093);
    write(video_registers + 0x24, 0x006C02EC);
    write(video_registers + 0x28, 0x002501FF);
    write(video_registers + 0x30, 0x200);
    write(video_registers + 0x34, 0x400);
    write(video_registers + 0x00, interlaced ? 0x42 : 0x02);
    write(audio_registers + 0x08, 1);
    write(audio_registers + 0x10, 48'681'812 / 32'000 - 1);
    // Deux tampons de 80 ms : la suite passe de l'un à l'autre.
    for (std::uint32_t at = 0; at < 0x2800; at += 4) machine.rdram().write<std::uint32_t>(0x00180000 + at, at * 0x00050003U);
    write(audio_registers + 0x00, 0x00180000);
    write(audio_registers + 0x04, 0x2800);
    write(audio_registers + 0x04, 0x2800);
}

// Restaure une copie de `original`, fait la même chose des deux côtés, et
// compare tout ce qu'un état contient.
template <class Action>
void continue_both(Machine& original, Action action, std::string_view message) {
    Machine restored{original.rom()};
    restored.load_state(original.save_state());
    action(original);
    action(restored);
    check(original.save_state() == restored.save_state(), message);
}

void continues_like_the_original(bool interlaced) {
    Machine original{counting_rom()};
    prepare(original, interlaced);
    original.set_controller(0, {.connected = true, .buttons = 0x8000, .stick_x = -20, .stick_y = 30});
    original.insert_accessory(0, Accessory::controller_pak);
    original.save_data().bytes()[12] = 34;
    for (int field = 0; field < 3; ++field) original.run_field();
    static_cast<void>(original.take_samples());

    const auto state = original.save_state();
    Machine restored{original.rom()};
    restored.load_state(state);
    check(restored.save_state() == state, "relu puis réécrit, le même état");
    check(restored.save_data().bytes()[12] == 34, "les sauvegardes en font partie");
    for (int field = 0; field < 4; ++field) {
        original.run_field();
        restored.run_field();
        check(original.frame().pixels == restored.frame().pixels && original.frame().width == restored.frame().width, "même image");
        check(original.take_samples() == restored.take_samples(), "même son");
    }
    check(!original.frame().pixels.empty(), "une image est bien affichée");
    check(original.save_state() == restored.save_state(), "même console à l'arrivée");
}

// L'état est pris entre un branchement et l'instruction qui le suit, une
// exception : la console doit encore savoir d'où elle venait.
void processor_stops_anywhere() {
    Bench bench;
    bench.machine.run_field();
    bench.cpu.floats().write_double(4, 0x3FF8000000000000ULL);
    bench.run({mips::lui(1, 0x1234), mips::mtc0(1, 9), mips::special(0x11, 0, 1, 0), mips::special(0x13, 0, 1, 0), mips::beq(0, 0, 4), 0x0000000C}, 5);
    continue_both(bench.machine, [](Machine& machine) {
        machine.cpu().step();
        check(machine.cpu().system().read(SystemControl::exception_pc) == Bench::code_address + 16, "exception rattachée au branchement");
        check((machine.cpu().system().read(SystemControl::cause) >> 31U & 1U) != 0, "et signalée comme telle");
        check(machine.cpu().system().read(SystemControl::count) >> 8U == 0x123400, "compteur gardé");
        // HI, LO, COUNT et un flottant passent dans les registres.
        for (const auto code : {mips::special(0x10, 2, 0, 0), mips::special(0x12, 3, 0, 0), mips::mfc0(4, 9), 0x44252000U}) {
            machine.rdram().write<std::uint32_t>(0x1000, code);
            machine.cpu().jump(Bench::code_address);
            machine.cpu().step();
        }
        check(machine.cpu().reg(2) == 0x12340000 && machine.cpu().reg(3) == 0x12340000, "HI et LO gardés");
        check(machine.cpu().reg(5) == 0x3FF8000000000000ULL, "flottant gardé");
    }, "processeur");
}

// Un programme du RSP sans fin, qui cumule dans ses registres des deux sortes.
void signal_program_goes_on() {
    Machine machine{build_rom()};
    std::uint32_t at = 0x04001000;
    for (const auto code : {mips::addiu(1, 1, 1), mips::mtc2(1, 1, 0), mips::vector(0x0F, 2, 1, 1), mips::vector(0x10, 3, 3, 2),
                            mips::vector_access(0x3A, 4, 3, 0, 0), mips::sw(1, 0, 0x20), mips::beq(0, 0, -7), mips::nop}) {
        machine.bus().write<std::uint32_t>(at, code);
        at += 4;
    }
    machine.bus().write<std::uint32_t>(0x04080000, 0);
    machine.bus().write<std::uint32_t>(0x04040010, 5);
    machine.run_field();
    const auto count = machine.bus().read<std::uint32_t>(0x04000020);
    check(count > 1000, "le programme tourne");
    continue_both(machine, [count](Machine& it) {
        it.run_field();
        check(it.bus().read<std::uint32_t>(0x04000020) > 2 * count - 100, "et continue de compter");
        check(it.bus().read<std::uint32_t>(0x04000000) != 0, "avec ses vecteurs");
    }, "RSP");
}

// Réglages du tracé, mémoire de textures, et une commande reçue à moitié.
void drawing_goes_on() {
    Machine machine{build_rom()};
    constexpr std::uint32_t list = 0x00200000, image = 0x00300000, texture = 0x00310000;
    const auto send = [end = list](Machine& it, std::uint32_t first, const rdp::List& commands) {
        std::uint32_t at = first;
        for (const auto word : commands) {
            it.rdram().write<std::uint32_t>(at, static_cast<std::uint32_t>(word >> 32U));
            it.rdram().write<std::uint32_t>(at + 4, static_cast<std::uint32_t>(word));
            at += 8;
        }
        if (first == end) it.bus().write<std::uint32_t>(0x04100000, first);
        it.bus().write<std::uint32_t>(0x04100004, at);
        it.run_field();
        return at;
    };
    for (std::uint32_t i = 0; i < 16; ++i) machine.rdram().write<std::uint32_t>(texture + i * 4, 0x11223300U + i);
    const auto textured = rdp::textured_rectangle(0, 0, 32, 8, 0, 0, 1, 1);
    const auto next = send(machine, list, {
        rdp::color_image(TexelFormat::rgba, TexelSize::bits32, 32, image), rdp::scissor(0, 0, 128, 64),
        rdp::texture_image(TexelFormat::rgba, TexelSize::bits32, 8, texture), rdp::tile(TexelFormat::rgba, TexelSize::bits32, 2, 0),
        rdp::load_tile(0, 0, 28, 4), rdp::modes(rdp::color_texture | rdp::no_dither), rdp::show(rdp::texel0), textured[0]});
    machine.rdram().cells().write_hidden(0x100, 2);
    const auto half_way = machine.save_state();
    continue_both(machine, [&](Machine& it) {
        check(it.rdram().hidden(0x100) == 2, "bits cachés gardés");
        check(it.rdram().read<std::uint32_t>(image + 4) == 0, "rien de tracé encore");
        send(it, next, {textured[1], rdp::full_sync});
        check(it.rdram().read<std::uint32_t>(image + 4) >> 8U == 0x112233, "texture tracée");
    }, "RDP");

    // Un état relu dans une console qui a servi : les réglages d'avant ne
    // doivent rien laisser.
    send(machine, next + 16, {rdp::show(rdp::primitive), rdp::primitive_color(0x445566FF), rdp::rectangle(0, 32, 128, 64)});
    check(machine.rdram().read<std::uint32_t>(image + 8 * 128) >> 8U == 0x445566, "couleur unie");
    machine.load_state(half_way);
    send(machine, next, {textured[1], rdp::full_sync});
    check(machine.rdram().read<std::uint32_t>(image + 4) >> 8U == 0x112233, "de nouveau la texture");
}

void transfers_go_on() {
    Machine machine{build_rom()};
    machine.bus().write<std::uint32_t>(0x1FC007C4, 0x12345678);
    machine.run_field();
    // Une copie de la cartouche bien plus longue qu'une trame.
    machine.bus().write<std::uint32_t>(0x04600000, 0x00100000);
    machine.bus().write<std::uint32_t>(0x04600004, 0x10000000);
    machine.bus().write<std::uint32_t>(0x0460000C, 0x003FFFFF);
    continue_both(machine, [](Machine& it) {
        check((it.bus().read<std::uint32_t>(0x04600010) & 1U) != 0, "copie en cours");
        check(it.bus().read<std::uint32_t>(0x1FC007C4) == 0x12345678, "RAM de la PIF");
        it.run_field();
    }, "copies");
}

void other_consoles_are_refused() {
    Machine machine{counting_rom()};
    const auto state = machine.save_state();
    const auto refused = [&](std::size_t at, std::uint8_t value) {
        auto changed = state;
        changed[at] = value;
        expect_failure<SaveStateError>([&] { machine.load_state(changed); }, "en-tête d'un autre état refusé");
    };
    refused(0, 0);
    refused(5, 99);
    refused(6, 3);
    refused(7, static_cast<std::uint8_t>(state[7] ^ 1U));
    Machine other{counting_rom('P')};
    expect_failure<SaveStateError>([&] { other.load_state(state); }, "autre ROM refusée");
    Machine small{machine.rom(), {.expansion_pak = false}};
    expect_failure<SaveStateError>([&] { small.load_state(state); }, "autre quantité de mémoire refusée");
}

void damaged_states_are_refused() {
    Machine machine{counting_rom()};
    prepare(machine, false);
    machine.run_field();
    const auto state = machine.save_state();
    for (const std::size_t kept : {std::size_t{0}, std::size_t{3}, std::size_t{40}, std::size_t{100}, state.size() / 2, state.size() - 1}) {
        Machine target{machine.rom()};
        expect_failure<SaveStateError>([&] { target.load_state(std::span{state}.first(kept)); }, "état tronqué refusé");
    }
    auto longer = state;
    longer.push_back(0);
    Machine target{machine.rom()};
    expect_failure<SaveStateError>([&] { target.load_state(longer); }, "octets en trop refusés");

    // La date courante suit l'en-tête de 40 octets : elle ne peut pas dépasser
    // celles qui viennent.
    auto late = state;
    late[40] = 0x01;
    expect_failure<SaveStateError>([&] { target.load_state(late); }, "date impossible refusée");
}

void states_never_exceed_the_announced_size() {
    Machine machine{counting_rom()};
    const auto fresh = machine.save_state().size();
    prepare(machine, true);
    machine.bus().write<std::uint32_t>(video_registers + 0x08, 640);
    machine.bus().write<std::uint32_t>(video_registers + 0x30, 0x400);
    machine.bus().write<std::uint32_t>(audio_registers + 0x04, 0x3FFF8);
    for (int field = 0; field < 40; ++field) machine.run_field();
    const auto grown = machine.save_state().size();
    check(grown > fresh + 640 * 400 * 4, "l'image entrelacée est dans l'état");
    check(grown <= fresh + Machine::state_growth, "sans dépasser la place annoncée");
}

} // namespace

int main() {
    try {
        continues_like_the_original(false);
        continues_like_the_original(true);
        processor_stops_anywhere();
        signal_program_goes_on();
        drawing_goes_on();
        transfers_go_on();
        other_consoles_are_refused();
        damaged_states_are_refused();
        states_never_exceed_the_announced_size();
    } catch (const std::exception& error) {
        std::cerr << "n64_state_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
