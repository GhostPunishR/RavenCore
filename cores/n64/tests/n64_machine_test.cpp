#include "check.hpp"
#include "cartridge/boot_chip.hpp"
#include "ravenemu/core.hpp"
#include "test_program.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iostream>

// La console assemblée : cartouche, démarrage, image, manettes et son.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

constexpr std::uint32_t video_registers = 0x04400000;
constexpr std::uint32_t audio_registers = 0x04500000;
constexpr std::uint32_t serial_registers = 0x04800000;
constexpr std::uint32_t interrupts_pending = 0x04300008;

void write(Machine& machine, std::uint32_t address, std::uint32_t value) { machine.bus().write<std::uint32_t>(address, value); }
std::uint32_t read(Machine& machine, std::uint32_t address) { return machine.bus().read<std::uint32_t>(address); }

void every_byte_order_is_accepted() {
    const auto image = build_rom();
    auto pairs = image;
    for (std::size_t i = 0; i < pairs.size(); i += 2) std::swap(pairs[i], pairs[i + 1]);
    auto words = image;
    for (std::size_t i = 0; i < words.size(); i += 4) std::reverse(words.begin() + static_cast<std::ptrdiff_t>(i), words.begin() + static_cast<std::ptrdiff_t>(i + 4));
    for (const auto& variant : {image, pairs, words}) {
        const Rom rom{variant};
        check(std::equal(rom.bytes().begin(), rom.bytes().end(), image.begin(), image.end()), "image remise dans l'ordre de la console");
        check(rom.header().title == "RAVEN TEST" && rom.header().game_code == "NRTE" && rom.header().tv == TvType::ntsc, "en-tête lu");
        check(rom.header().entry_point == 0x80000400, "point d'entrée lu");
    }
    check(Rom{build_rom({}, 'P')}.header().tv == TvType::pal, "la région P est PAL");
    expect_failure<ravenemu::RomLoadError>([] { static_cast<void>(Rom{std::vector<std::uint8_t>(0x2000)}); }, "image sans signature refusée");
    expect_failure<ravenemu::RomLoadError>([] { static_cast<void>(Rom{std::vector<std::uint8_t>(16, 0x80)}); }, "image trop courte refusée");
}

void boot_runs_the_cartridge_program() {
    // Ce programme de démarrage note la graine et la norme vidéo reçues.
    Machine machine{build_rom({mips::lui(1, 0xA000), mips::sw(22, 1, 0x200), mips::sw(20, 1, 0x204), mips::sw(29, 1, 0x208)})};
    machine.run_field();
    check(machine.rdram().read<std::uint32_t>(0x200) == boot_seed(BootChip::cic_6102), "graine du circuit 6102");
    check(machine.rdram().read<std::uint32_t>(0x204) == 1, "norme NTSC");
    check(machine.rdram().read<std::uint32_t>(0x208) == 0xA4001FF0, "pile dans l'IMEM");
    check(machine.rdram().read<std::uint32_t>(0x318) == Rdram::expanded_size, "taille de la mémoire");

    Machine small{build_rom(), MachineOptions{false}};
    check(small.rdram().read<std::uint32_t>(0x318) == Rdram::standard_size, "sans Expansion Pak");
}

void configure_picture(Machine& machine, std::uint32_t type) {
    write(machine, video_registers + 0x04, 0x00100000);
    write(machine, video_registers + 0x08, 320);
    write(machine, video_registers + 0x0C, 0x200);
    write(machine, video_registers + 0x18, 525);
    write(machine, video_registers + 0x1C, 3093);
    write(machine, video_registers + 0x24, 0x006C02EC);
    write(machine, video_registers + 0x28, 0x002501FF);
    write(machine, video_registers + 0x30, 0x200);
    write(machine, video_registers + 0x34, 0x400);
    write(machine, video_registers + 0x00, type);
}

void framebuffer_is_shown() {
    Machine machine{build_rom()};
    configure_picture(machine, 2);
    machine.rdram().write<std::uint16_t>(0x00100000, 0xF801); // rouge
    machine.rdram().write<std::uint16_t>(0x00100000 + 2 * (320 * 100 + 7), 0x003F); // bleu
    machine.run_field();
    machine.run_field();
    const auto& frame = machine.frame();
    check(frame.width == 320 && frame.height == 237, "zone visible : 320 × 237");
    check(frame.pixels[0] == 0xFF0000, "premier point, 16 bits");
    check(frame.pixels[320 * 100 + 7] == 0x0000FF, "un point au milieu");

    configure_picture(machine, 3);
    machine.rdram().write<std::uint32_t>(0x00100000 + 4 * 320, 0x12345678);
    machine.run_field();
    check(machine.frame().pixels[320] == 0x123456, "32 bits : rouge, vert, bleu");

    write(machine, video_registers + 0x00, 0);
    machine.run_field();
    check(machine.frame().pixels[320] == 0, "image coupée : noir");
}

// Un programme redessine souvent son image dès que la dernière ligne visible est
// passée : la trame montrée est celle d'avant.
void picture_is_taken_after_its_last_line() {
    Machine machine{build_rom({mips::lui(8, 0xA440), mips::lui(10, 0xA010), mips::addiu(11, 0, -1), // registres vidéo, image, blanc
                               mips::lw(9, 8, 0x10), mips::immediate(0x0A, 9, 9, 0x202), mips::immediate(0x05, 0, 9, -3), mips::nop, // ligne >= 0x202
                               mips::sw(11, 10, 0), mips::beq(0, 0, -1), mips::nop})};
    configure_picture(machine, 2);
    machine.run_field();
    check(machine.rdram().read<std::uint32_t>(0x00100000) == 0xFFFFFFFF, "le programme a redessiné en bas de l'écran");
    check(machine.frame().pixels[0] == 0, "l'image était déjà passée");
    machine.run_field();
    check(machine.frame().pixels[0] == 0xFFFFFF, "la suivante montre le changement");
}

void interlaced_fields_are_woven() {
    Machine machine{build_rom()};
    configure_picture(machine, 0x40 | 2);
    write(machine, video_registers + 0x18, 524);
    // Les deux trames montrent la même mémoire, qui change entre elles.
    machine.run_field();
    std::fill_n(machine.rdram().bytes().begin() + 0x00100000, 320 * 240 * 2, std::uint8_t{0xFF});
    machine.run_field();
    const auto& frame = machine.frame();
    check(frame.height == 474, "deux trames par image");
    check(frame.pixels[0] != frame.pixels[320], "chacune porte une ligne sur deux");
}

void video_timing_follows_the_standard() {
    Machine machine{build_rom()};
    configure_picture(machine, 2);
    check(std::abs(machine.field_rate() - 59.826) < 0.01, "NTSC progressif : 59,83 trames par seconde");
    write(machine, video_registers + 0x18, 524);
    check(std::abs(machine.field_rate() - 59.94) < 0.01, "NTSC entrelacé : 59,94");
    Machine pal{build_rom({}, 'P')};
    check(std::abs(pal.field_rate() - 49.92) < 0.05, "PAL : 50 environ");

    machine.run_field();
    check((read(machine, interrupts_pending) & 8U) != 0, "l'interruption vidéo arrive à sa ligne");
    write(machine, video_registers + 0x10, 0);
    check((read(machine, interrupts_pending) & 8U) == 0, "écrire VI_CURRENT l'acquitte");
}

void controllers_answer_through_the_peripheral_chip() {
    Machine machine{build_rom()};
    ControllerState state;
    state.connected = true;
    state.press(Button::a);
    state.press(Button::c_left);
    state.stick_x = -50;
    state.stick_y = 80;
    machine.set_controller(0, state);

    // Port 0 : lecture des boutons. Port 1 : rien de branché. Fin.
    auto& ram = machine.rdram();
    ram.write<std::uint32_t>(0x2000, 0xFF010401);
    ram.write<std::uint32_t>(0x2004, 0xFFFFFFFF);
    ram.write<std::uint32_t>(0x2008, 0xFF010401);
    ram.write<std::uint32_t>(0x200C, 0xFFFFFFFF);
    ram.write<std::uint32_t>(0x2010, 0xFE000000);
    ram.write<std::uint32_t>(0x203C, 0x00000001);
    write(machine, serial_registers + 0x00, 0x2000);
    write(machine, serial_registers + 0x10, 0x1FC007C0);
    check((read(machine, serial_registers + 0x18) & 1U) != 0, "copie en cours");
    machine.run_field();
    check((read(machine, serial_registers + 0x18) & 0x1001U) == 0x1000, "copie finie, interruption levée");
    write(machine, serial_registers + 0x18, 0);
    write(machine, serial_registers + 0x04, 0x1FC007C0);
    machine.run_field();
    check(ram.read<std::uint32_t>(0x2000) == 0xFF010401, "commande intacte");
    check(ram.read<std::uint32_t>(0x2004) == 0x8002CE50, "boutons A et C gauche, manche à (-50, 80)");
    check(ram.read<std::uint32_t>(0x2008) == 0xFF018401, "port vide : « pas d'appareil »");
}

void audio_buffers_play_one_after_the_other() {
    Machine machine{build_rom()};
    machine.rdram().write<std::uint32_t>(0x2000, 0x1234FEDC);
    write(machine, audio_registers + 0x08, 1);
    write(machine, audio_registers + 0x10, 48'681'812 / 32'000 - 1);
    write(machine, audio_registers + 0x00, 0x2000);
    write(machine, audio_registers + 0x04, 320 * 4); // un centième de seconde
    check((read(machine, interrupts_pending) & 4U) != 0, "une place reste libre : interruption");
    write(machine, audio_registers + 0x0C, 0);
    write(machine, audio_registers + 0x04, 320 * 4);
    check((read(machine, audio_registers + 0x0C) & 0xC0000000U) == 0xC0000000U, "deux tampons : plein et occupé");
    check((read(machine, interrupts_pending) & 4U) == 0, "pas d'interruption de plus");
    machine.run_field();
    check((read(machine, interrupts_pending) & 4U) != 0, "le second tampon commence : interruption");
    check((read(machine, audio_registers + 0x0C) & 0xC0000000U) == 0x40000000U, "une place s'est libérée");
    const auto samples = machine.take_samples();
    check(samples.size() == 1280 && samples[0] == 0x1234 && samples[1] == static_cast<std::int16_t>(0xFEDC), "échantillons gauche et droit");
    check(std::abs(static_cast<int>(machine.sample_rate()) - 32'000) < 30, "cadence");
    machine.run_field();
    machine.run_field();
    check((read(machine, audio_registers + 0x0C) & 0xC0000000U) == 0, "fini");
}

} // namespace

int main() {
    try {
        every_byte_order_is_accepted();
        boot_runs_the_cartridge_program();
        framebuffer_is_shown();
        picture_is_taken_after_its_last_line();
        interlaced_fields_are_woven();
        video_timing_follows_the_standard();
        controllers_answer_through_the_peripheral_chip();
        audio_buffers_play_one_after_the_other();
    } catch (const std::exception& error) {
        std::cerr << "n64_machine_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
