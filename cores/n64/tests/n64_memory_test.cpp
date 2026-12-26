#include "check.hpp"
#include "test_program.hpp"

#include <exception>
#include <iostream>

// La carte mémoire, les interfaces du RCP et leurs copies.
namespace {

using namespace ravenemu::n64;
using namespace ravenemu::n64::testing;
using ravenemu::testing::check;

constexpr std::uint32_t signal_memory = 0x04000000;
constexpr std::uint32_t signal_registers = 0x04040000;
constexpr std::uint32_t mips_registers = 0x04300000;
constexpr std::uint32_t peripheral_registers = 0x04600000;
constexpr std::uint32_t cartridge = 0x10000000;

std::uint32_t read(Bench& bench, std::uint32_t address) { return bench.machine.bus().read<std::uint32_t>(address); }
void write(Bench& bench, std::uint32_t address, std::uint32_t value) { bench.machine.bus().write<std::uint32_t>(address, value); }

std::uint8_t rom_byte(std::uint32_t offset) { return static_cast<std::uint8_t>(offset ^ (offset >> 8U)); }

void devices_only_take_whole_words() {
    Bench bench;
    auto& bus = bench.machine.bus();
    write(bench, signal_memory, 0xFFFFFFFF);
    bus.write<std::uint8_t>(signal_memory + 1, 0x12345678);
    check(read(bench, signal_memory) == 0x56780000, "un octet écrit à la RSP remplace le mot, registre décalé");
    bus.write<std::uint16_t>(signal_memory + 2, 0x12345678);
    check(read(bench, signal_memory) == 0x12345678, "un demi-mot aussi");
    write(bench, signal_memory + 4, 0xCAFEBABE);
    bus.write<std::uint64_t>(signal_memory, 0x1122334455667788ULL);
    check(read(bench, signal_memory) == 0x11223344 && read(bench, signal_memory + 4) == 0xCAFEBABE, "64 bits : moitié haute seule");
    check(bus.read<std::uint8_t>(signal_memory + 2) == 0x33, "les lectures courtes sont justes");
    check(read(bench, signal_memory + 0x3E000) == 0x11223344, "les 8 Kio se répètent");

    bus.write<std::uint8_t>(0x101, 0x12345678);
    check(bench.ram.read<std::uint32_t>(0x100) == 0x00780000, "la RDRAM, elle, écrit l'octet seul");
    check(read(bench, 0x00800000) == 0, "au-delà de la mémoire, zéro");
}

void cartridge_bus_moves_halfwords() {
    Bench bench;
    auto& bus = bench.machine.bus();
    const auto at = [](std::uint32_t offset) {
        return static_cast<std::uint16_t>((rom_byte(offset) << 8U) | rom_byte(offset + 1U));
    };
    check(bus.read<std::uint16_t>(cartridge + 0x1000) == at(0x1000), "demi-mot aligné sur 4");
    check(bus.read<std::uint16_t>(cartridge + 0x1002) == at(0x1004), "l'autre lit deux octets plus loin");
    check(read(bench, cartridge + 0x01234560) == 0x45604562, "sans mémoire, le bus rend l'adresse");

    write(bench, cartridge + 0x1000, 0xBADC0FFE);
    write(bench, cartridge + 0x1000, 0x12345678);
    check((read(bench, peripheral_registers + 0x10) & 2U) != 0, "une écriture occupe le bus");
    check(read(bench, cartridge + 0x1004) == 0xBADC0FFE, "la lecture suivante retrouve le premier mot écrit");
    check(read(bench, cartridge + 0x1004) != 0xBADC0FFE, "une seule fois");
}

void cartridge_dma_copies_and_interrupts() {
    Bench bench;
    write(bench, peripheral_registers + 0x00, 0x2000);
    write(bench, peripheral_registers + 0x04, cartridge + 0x1100);
    write(bench, peripheral_registers + 0x0C, 0xFF);
    check((read(bench, peripheral_registers + 0x10) & 1U) != 0, "DMA en cours");
    bench.machine.run_field();
    check((read(bench, peripheral_registers + 0x10) & 9U) == 8U, "DMA fini, interruption levée");
    check((read(bench, mips_registers + 0x08) & 0x10U) != 0, "MI_INTR la montre");
    for (std::uint32_t i = 0; i < 0x100; ++i) check(bench.ram.read<std::uint8_t>(0x2000 + i) == rom_byte(0x1100 + i), "octets copiés");
    check(read(bench, peripheral_registers + 0x00) == 0x2100 && read(bench, peripheral_registers + 0x04) == cartridge + 0x1200, "adresses avancées");
    write(bench, peripheral_registers + 0x10, 2);
    check((read(bench, mips_registers + 0x08) & 0x10U) == 0, "acquittée");
}

// Règles mesurées sur console (nemu64-test, « misaligned ») : le premier bloc
// perd à sa fin autant d'octets que l'adresse est décalée.
void misaligned_cartridge_dma_loses_bytes() {
    Bench bench;
    std::fill_n(bench.ram.bytes().begin() + 0x2000, 0x200, std::uint8_t{0xAA});
    write(bench, peripheral_registers + 0x00, 0x2006);
    write(bench, peripheral_registers + 0x04, cartridge + 0x1100);
    write(bench, peripheral_registers + 0x0C, 284 - 1);
    for (std::uint32_t i = 0; i < 284; ++i) {
        const bool lost = i >= 128 - 12 && i < 128 - 6;
        check(bench.ram.read<std::uint8_t>(0x2006 + i) == (lost ? 0xAA : rom_byte(0x1100 + i)), "trou à la fin du premier bloc");
    }
    check(bench.ram.read<std::uint8_t>(0x2006 + 284) == 0xAA, "rien au-delà");
}

void signal_dma_wraps_inside_its_bank() {
    Bench bench;
    for (std::uint32_t i = 0; i < 64; i += 4) bench.ram.write<std::uint32_t>(0x3000 + i, 0xA0000000U + i);
    write(bench, signal_memory, 0);
    write(bench, signal_registers + 0x00, 0x1FF8); // fin de l'IMEM
    write(bench, signal_registers + 0x04, 0x3000);
    write(bench, signal_registers + 0x08, 15);
    check(read(bench, signal_memory + 0x1FF8) == 0xA0000000U, "première rangée à la fin de l'IMEM");
    check(read(bench, signal_memory + 0x1000) == 0xA0000008U, "la suite revient au début de l'IMEM");
    check(read(bench, signal_memory) == 0, "la DMEM n'est pas touchée");

    // Deux rangées de 8 octets, 8 octets sautés entre elles.
    write(bench, signal_registers + 0x00, 0x100);
    write(bench, signal_registers + 0x04, 0x3000);
    write(bench, signal_registers + 0x08, (8U << 20U) | (1U << 12U) | 7U);
    check(read(bench, signal_memory + 0x100) == 0xA0000000U && read(bench, signal_memory + 0x108) == 0xA0000010U, "rangées espacées");
}

void interrupt_mask_and_mode_registers() {
    Bench bench;
    write(bench, mips_registers + 0x0C, 0xAAA); // lève les six masques
    check(read(bench, mips_registers + 0x0C) == 0x3F, "masques levés");
    write(bench, mips_registers + 0x0C, 0x003);
    check(read(bench, mips_registers + 0x0C) == 0x3F, "lever et baisser ensemble ne change rien");
    write(bench, mips_registers + 0x0C, 0x001);
    check(read(bench, mips_registers + 0x0C) == 0x3E, "masque du RSP baissé");
    check(read(bench, mips_registers + 0x04) == 0x02020102, "version du RCP");

    write(bench, signal_registers + 0x10, 0x10); // interruption du RSP, par logiciel
    check((bench.system(SystemControl::cause) & 0x400U) == 0, "masquée, elle n'atteint pas le processeur");
    write(bench, mips_registers + 0x0C, 0x002);
    check((bench.system(SystemControl::cause) & 0x400U) != 0, "démasquée, si");
    write(bench, signal_registers + 0x10, 0x08);
    check((bench.system(SystemControl::cause) & 0x400U) == 0, "acquittée");
    check(read(bench, signal_registers + 0x1C) == 0 && read(bench, signal_registers + 0x1C) == 1, "le sémaphore se prend en le lisant");
}

} // namespace

int main() {
    try {
        devices_only_take_whole_words();
        cartridge_bus_moves_halfwords();
        cartridge_dma_copies_and_interrupts();
        misaligned_cartridge_dma_loses_bytes();
        signal_dma_wraps_inside_its_bank();
        interrupt_mask_and_mode_registers();
    } catch (const std::exception& error) {
        std::cerr << "n64_memory_test : " << error.what() << '\n';
        return 1;
    }
    return 0;
}
