#include "machine/machine.hpp"
#include "ravenemu/core.hpp"

#include "check.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

/**
 * Machine DS complète, démarrée directement sur une ROM écrite pour ce test
 * (programmes assemblés par llvm-mc, source en commentaire) :
 * - l'ARM9 envoie 41 à l'ARM7 par la FIFO d'IPC, et l'ARM7 renvoie 42 ;
 * - l'ARM9 divise 100 par 7 avec le diviseur matériel ;
 * - l'ARM7 appelle Div du BIOS (SWI 09h) : -100 / 7 ;
 * - l'ARM9 installe son gestionnaire d'IRQ à DTCM + 0x3FFC, permet l'IRQ
 *   de V-Blank, puis compte les images par VBlankIntrWait (SWI 05h) ;
 * - décompressions par fonctions de rappel (callback_decompression_test).
 * Résultats en RAM principale à 0x02200000.
 */
namespace {

using namespace ravenemu::nds;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

constexpr std::uint32_t arm9_address = 0x0200'0000U;
constexpr std::uint32_t arm7_address = 0x037f'8000U;
constexpr std::uint32_t results = 0x0220'0000U;

const std::initializer_list<std::uint32_t> arm9_program{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03902U,  // mov r3, #0x8000
    0xe3833008U,  // orr r3, r3, #0x8
    0xe5823184U,  // str r3, [r2, #0x184]       ; FIFO activée et vidée
    0xe3a03029U,  // mov r3, #41
    0xe5823188U,  // str r3, [r2, #0x188]
    // .Lwait_reply:
    0xe5923184U,  // ldr r3, [r2, #0x184]
    0xe3130c01U,  // tst r3, #0x100             ; réception vide ?
    0x1afffffcU,  // bne .Lwait_reply
    0xe3a08641U,  // mov r8, #0x04100000
    0xe5989000U,  // ldr r9, [r8]
    0xe3a03000U,  // mov r3, #0
    0xe5823280U,  // str r3, [r2, #0x280]       ; DIVCNT : 32/32
    0xe3a03064U,  // mov r3, #100
    0xe5823290U,  // str r3, [r2, #0x290]
    0xe3a03007U,  // mov r3, #7
    0xe5823298U,  // str r3, [r2, #0x298]
    // .Lwait_div:
    0xe5923280U,  // ldr r3, [r2, #0x280]
    0xe3130902U,  // tst r3, #0x8000            ; occupé ?
    0x1afffffcU,  // bne .Lwait_div
    0xe592a2a0U,  // ldr r10, [r2, #0x2a0]
    0xe592b2a8U,  // ldr r11, [r2, #0x2a8]
    0xe3a07622U,  // mov r7, #0x02200000
    0xe8870e00U,  // stmia r7, {r9, r10, r11}
    0xe287700cU,  // add r7, r7, #12
    0xe3a06000U,  // mov r6, #0
    0xe3a0079fU,  // mov r0, #0x027c0000
    0xe3800c3fU,  // orr r0, r0, #0x3f00
    0xe38000fcU,  // orr r0, r0, #0xfc
    0xe28f1024U,  // adr r1, .Lirq
    0xe5801000U,  // str r1, [r0]               ; [DTCM + 0x3FFC]
    0xe3a03008U,  // mov r3, #8
    0xe1c230b4U,  // strh r3, [r2, #4]          ; DISPSTAT : IRQ de V-Blank
    0xe3a03001U,  // mov r3, #1
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xe5823208U,  // str r3, [r2, #0x208]       ; IME
    // .Lloop:
    0xef050000U,  // swi #0x050000              ; VBlankIntrWait
    0xe2866001U,  // add r6, r6, #1
    0xe5876000U,  // str r6, [r7]
    0xeafffffbU,  // b .Lloop
    // .Lirq:
    0xe3a00301U,  // mov r0, #0x04000000
    0xe5901214U,  // ldr r1, [r0, #0x214]
    0xe5801214U,  // str r1, [r0, #0x214]       ; acquitte IF
    0xe3a0279fU,  // mov r2, #0x027c0000
    0xe3822c3fU,  // orr r2, r2, #0x3f00
    0xe38220f8U,  // orr r2, r2, #0xf8
    0xe5923000U,  // ldr r3, [r2]
    0xe1833001U,  // orr r3, r3, r1
    0xe5823000U,  // str r3, [r2]               ; drapeaux du BIOS à DTCM + 0x3FF8
    0xe12fff1eU,  // bx lr
};

const std::initializer_list<std::uint32_t> arm7_program{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03902U,  // mov r3, #0x8000
    0xe3833008U,  // orr r3, r3, #0x8
    0xe5823184U,  // str r3, [r2, #0x184]
    // .Lwait:
    0xe5923184U,  // ldr r3, [r2, #0x184]
    0xe3130c01U,  // tst r3, #0x100
    0x1afffffcU,  // bne .Lwait
    0xe3a04641U,  // mov r4, #0x04100000
    0xe5945000U,  // ldr r5, [r4]
    0xe2855001U,  // add r5, r5, #1
    0xe5825188U,  // str r5, [r2, #0x188]
    0xe3e00063U,  // mvn r0, #99
    0xe3a01007U,  // mov r1, #7
    0xef090000U,  // swi #0x090000              ; Div
    0xe3a06622U,  // mov r6, #0x02200000
    0xe2866010U,  // add r6, r6, #0x10
    0xe886000bU,  // stmia r6, {r0, r1, r3}
    0xeafffffeU,  // b .
};

void put32(std::vector<std::uint8_t>& rom, std::size_t at, std::uint32_t value) {
    for (unsigned byte = 0; byte < 4; ++byte) rom[at + byte] = static_cast<std::uint8_t>(value >> (8U * byte));
}

std::vector<std::uint8_t> test_rom(std::string_view game_code = "####",
                                   std::initializer_list<std::uint32_t> arm9 = arm9_program,
                                   std::initializer_list<std::uint32_t> arm7 = arm7_program) {
    std::vector<std::uint8_t> rom(0x800);
    const std::string_view title{"RAVENTEST"};
    for (std::size_t index = 0; index < title.size(); ++index) rom[index] = static_cast<std::uint8_t>(title[index]);
    for (std::size_t index = 0; index < game_code.size(); ++index)
        rom[0x0c + index] = static_cast<std::uint8_t>(game_code[index]);
    const auto place = [&](std::size_t header, std::size_t offset, std::uint32_t address,
                           std::initializer_list<std::uint32_t> code) {
        put32(rom, header, static_cast<std::uint32_t>(offset));
        put32(rom, header + 4, address);
        put32(rom, header + 8, address);
        put32(rom, header + 12, static_cast<std::uint32_t>(code.size() * 4));
        for (const auto word : code) {
            put32(rom, offset, word);
            offset += 4;
        }
    };
    place(0x20, 0x200, arm9_address, arm9);
    place(0x30, 0x400, arm7_address, arm7);
    const auto crc = crc16(std::span<const std::uint8_t>{rom}.first(0x15e));
    rom[0x15e] = static_cast<std::uint8_t>(crc);
    rom[0x15f] = static_cast<std::uint8_t>(crc >> 8U);
    return rom;
}

std::uint32_t main_word(Machine& machine, std::uint32_t address) { return load(machine.hw.memory.main(address), 4); }

void direct_boot_test() {
    Machine machine{test_rom()};
    auto& memory = machine.hw.memory;
    check(load(memory.main(arm9_address), 4) == 0xe3a0'2301U, "binaire ARM9 en RAM principale");
    check(load(memory.wram7(arm7_address), 4) == 0xe3a0'2301U && memory.wram_control == 3,
          "binaire ARM7 en WRAM, les 32 Kio partagés à l'ARM7");
    check(main_word(machine, 0x027f'fe00U) == 0x4556'4152U && main_word(machine, 0x027f'fe28U) == arm9_address,
          "en-tête recopié à 0x027FFE00");
    check(main_word(machine, 0x027f'f800U) == 0xc2U && (main_word(machine, 0x027f'fc40U) & 0xffffU) == 1,
          "identifiant de puce et indicateur de démarrage");
    check(machine.arm9.pc() == arm9_address && machine.arm7.pc() == arm7_address, "points d'entrée");
    check(machine.arm9.vector_base == 0xffff'0000U && machine.hw.cp15.dtcm_base() == 0x027c'0000U,
          "CP15 : vecteurs hauts, DTCM à 0x027C0000");
    check((main_word(machine, 0x027f'fc80U) & 0xffffU) == 5 && (main_word(machine, 0x027f'fc86U) & 0xffffU) == u'R' &&
              (main_word(machine, 0x027f'fc9aU) & 0xffffU) == 8,
          "réglages utilisateur générés : version 5, pseudo de 8 lettres");
    check(machine.hw.sound.read(0x104, 0) == 0x200, "biais du son à 200h, comme le laisse le firmware");
    check((main_word(machine, 0x027f'fce4U) & 7U) == 2, "langue par défaut : français");
}

// Réglages utilisateur donnés à la machine : dans leur copie en RAM et dans
// les deux exemplaires de la Flash du firmware, que le jeu peut relire.
void user_settings_test() {
    UserSettings settings;
    settings.language = 1;  // anglais
    settings.nickname = u"Ana";
    Machine machine{std::make_shared<const std::vector<std::uint8_t>>(test_rom()), settings};
    check((main_word(machine, 0x027f'fce4U) & 7U) == 1 && (main_word(machine, 0x027f'fc86U) & 0xffffU) == u'A' &&
              (main_word(machine, 0x027f'fc9aU) & 0xffffU) == 3,
          "réglages en RAM : langue et pseudo de l'hôte");
    const auto firmware = machine.hw.spi.firmware().data();
    for (const std::size_t area : {0x3fe00U, 0x3ff00U})
        check((firmware[area + 0x64] & 7U) == 1 && firmware[area + 0x1a] == 3, "réglages dans la Flash du firmware");
}

// SoundBias (SWI 08h) de l'ARM7 : le biais descend pas à pas, et l'ARM7 reste
// dans le BIOS pendant toute la rampe (200h pas de 120h × 4 cycles, plus
// d'une image).
void sound_bias_test() {
    const std::initializer_list<std::uint32_t> program{
        0xe3a00000U,  // mov r0, #0
        0xe3a01e12U,  // mov r1, #0x120
        0xef080000U,  // swi #0x080000              ; SoundBias
        0xe3a02622U,  // mov r2, #0x02200000
        0xe3a03001U,  // mov r3, #1
        0xe5823040U,  // str r3, [r2, #0x40]
        0xeafffffeU,  // b .
    };
    Machine machine{test_rom("####", {0xeafffffeU}, program)};
    machine.run_frame();
    const auto during = machine.hw.sound.read(0x104, machine.hw.now);
    check(during > 0 && during < 0x200 && main_word(machine, results + 0x40) == 0,
          "pendant la rampe : biais entre 0 et 200h, ARM7 dans le BIOS");
    machine.run_frame();
    check(machine.hw.sound.read(0x104, machine.hw.now) == 0 && main_word(machine, results + 0x40) == 1,
          "rampe finie : biais à 0, l'ARM7 reprend");
}

// Affichage depuis la RAM principale (mode 3 du moteur A, sur l'écran du
// bas) : la DMA 3 en mode 4 envoie l'image par rafales de 4 mots à
// DISP_MMEM_FIFO. Activée en cours d'image, elle attend la ligne 0 suivante.
void main_memory_display_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus9;
    constexpr std::uint32_t bitmap = 0x0210'0000U;
    const auto color = [](std::uint32_t x, std::uint32_t y) {
        return static_cast<std::uint16_t>((x & 31U) | ((y & 31U) << 5U) | ((x >> 3U) << 10U));
    };
    for (std::uint32_t y = 0; y < 192; ++y)
        for (std::uint32_t x = 0; x < 256; ++x) store(machine.hw.memory.main(bitmap + (y * 256 + x) * 2), color(x, y) | 0x8000U, 2);
    const auto bottom = [&](std::uint32_t x, std::uint32_t y) { return machine.frame()[Hardware::screen_pixels + y * 256 + x]; };
    machine.run_frame();
    machine.run_for((LcdTiming::lines - LcdTiming::visible_lines + 100) * LcdTiming::line_cycles);  // ligne 100
    check(machine.hw.lcd.line() == 100, "ligne 100 de l'image suivante");
    bus.write32(0x0400'0000U, 0x0003'0000U);  // DISPCNT : mode 3
    bus.write32(0x0400'00d4U, bitmap);
    bus.write32(0x0400'00d8U, 0x0400'0068U);
    bus.write32(0x0400'00dcU, 0xa640'0004U);  // activée, mode 4, 32 bits, répétée, destination fixe, 4 mots
    machine.run_frame();
    // La ligne 100 était déjà dessinée, écran éteint (blanc).
    check(bottom(0, 100) == 0xffff'ffffU && bottom(0, 101) == 0xff00'0000U && bottom(255, 191) == 0xff00'0000U &&
              machine.hw.dma9[3].current_source == bitmap,
          "activée en cours d'image : la DMA attend la ligne 0, la FIFO vide s'affiche noire");
    machine.run_frame();
    auto same = true;
    for (std::uint32_t y = 0; y < 192; ++y)
        for (std::uint32_t x = 0; x < 256; ++x) same = same && bottom(x, y) == to_argb(color(x, y), 0);
    check(same && machine.hw.dma9[3].current_source == bitmap + 256 * 192 * 2,
          "image entière lue en RAM principale, 32 rafales de 4 mots par ligne ; bit 15 ignoré");
    // Arrêtée puis relancée en cours d'image, la DMA attend de nouveau la ligne 0.
    machine.run_for((LcdTiming::lines - LcdTiming::visible_lines + 100) * LcdTiming::line_cycles);
    bus.write32(0x0400'00dcU, 0);
    bus.write32(0x0400'00d4U, bitmap);
    bus.write32(0x0400'00dcU, 0xa640'0004U);
    machine.run_frame();
    check(machine.hw.dma9[3].current_source == bitmap, "relancée en cours d'image : rien avant la ligne 0");
    machine.run_frame();
    check(machine.hw.dma9[3].current_source == bitmap + 256 * 192 * 2 && bottom(17, 133) == to_argb(color(17, 133), 0),
          "puis l'image entière à l'image suivante");
    // Le CPU peut aussi écrire la FIFO ; elle garde au plus deux lignes.
    bus.write32(0x0400'00dcU, 0);
    for (std::uint32_t word = 0; word < 300; ++word) bus.write32(0x0400'0068U, 0x001f'001fU);
    check(bus.read32(0x0400'0068U) == 0, "DISP_MMEM_FIFO en écriture seule");
    machine.run_frame();
    check(bottom(255, 1) == to_argb(0x1f, 0) && bottom(0, 2) == 0xff00'0000U, "écrite par le CPU : deux lignes gardées, puis noir");
}

// Interruption de l'horloge jusqu'à l'ARM7 : RCNT et l'état 2 réglés par le
// bus de l'ARM7, l'IRQ 7 levée par l'ordonnanceur au début de la minute.
void rtc_interrupt_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus7;
    const auto lines = [&](std::uint32_t value) { bus.write16(0x0400'0138U, value); };
    const auto send = [&](std::uint32_t byte) {
        for (unsigned bit = 0; bit < 8; ++bit) {
            const auto data = (byte >> bit) & 1U;
            lines(0x74U | data);
            lines(0x76U | data);
        }
    };
    machine.set_date_time({2026, 11, 27, 21, 30, 59});  // sans interruption : rien de programmé
    bus.write16(0x0400'0134U, 0x8100);  // RCNT : mode général, interruption de SI
    lines(0x72);
    lines(0x76);
    send(0x46);  // écriture de l'état 2
    send(0x07);  // INT1 : chaque minute, basse 7,9 ms
    lines(0x72);  // l'écriture par le bus programme le début de la minute
    check((bus.read16(0x0400'0134U) & 4U) != 0 && (machine.hw.irq7.flags() & (1U << irq::rtc)) == 0, "SI haut, pas d'IRQ");
    machine.run_until(system_clock_hz + 1000);
    check((bus.read16(0x0400'0134U) & 4U) == 0 && (machine.hw.irq7.flags() & (1U << irq::rtc)) != 0,
          "21:31:00 : SI bas et IRQ 7 de l'ARM7");
    machine.hw.irq7.write(0x214, 1U << irq::rtc, 0xffff'ffffU);
    machine.run_until(system_clock_hz + 2 * LcdTiming::frame_cycles);
    machine.set_date_time({2026, 11, 27, 21, 31, 59});  // l'hôte change l'heure : la minute suivante aussi
    machine.run_until(machine.hw.now + system_clock_hz + 1000);
    check((bus.read16(0x0400'0134U) & 4U) == 0 && (machine.hw.irq7.flags() & (1U << irq::rtc)) != 0,
          "date changée par l'hôte : IRQ 7 au début de sa minute suivante");
}

// Moteur de géométrie dans la machine, par le bus de l'ARM9 : IRQ 21 tenue
// tant que sa condition est vraie, CPU arrêté devant le FIFO plein,
// SWAP_BUFFERS libéré au V-Blank, DMA de géométrie (mode 7) par blocs.
void geometry_machine_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus9;
    const auto clip = [&](unsigned index) { return bus.read32(0x0400'0640U + index * 4); };
    const auto irq21 = [&] { return (machine.hw.irq9.flags() & (1U << irq::geometry_fifo)) != 0; };
    bus.write32(0x0400'0600U, 0x8000'0000U);  // GXSTAT : IRQ quand le FIFO est vide
    bus.write32(0x0400'0214U, 1U << irq::geometry_fifo);
    check(irq21(), "FIFO vide : IF bit 21, que l'acquittement n'efface pas");
    bus.write32(0x0400'0600U, 0);
    bus.write32(0x0400'0214U, 1U << irq::geometry_fifo);
    check(!irq21(), "IRQ du FIFO coupée : acquittée");

    // 600 MTX_IDENTITY (19 cycles chacune) : le moteur n'en garde que 261
    // (FIFO, PIPE, commande en cours), le CPU ne finit donc pas avant que 339
    // se soient exécutées. Sans attente, une écriture coûte 4 cycles système.
    const auto start = machine.hw.arm9_cycles;
    for (int write = 0; write < 600; ++write) bus.write32(0x0400'0454U, 0);
    check(machine.hw.arm9_cycles - start >= 2 * 19 * (600 - 261), "FIFO plein : le CPU attend la fin des commandes");

    machine.run_frame();
    machine.run_for((LcdTiming::lines - LcdTiming::visible_lines + 10) * LcdTiming::line_cycles);
    bus.write32(0x0400'0440U, 1);  // MTX_MODE : position
    for (const auto parameter : {0x1000U, 0U, 0U}) bus.write32(0x0400'0470U, parameter);  // MTX_TRANS
    bus.write32(0x0400'0540U, 0);  // SWAP_BUFFERS
    bus.write32(0x0400'0454U, 0);  // MTX_IDENTITY
    machine.run_for(10 * LcdTiming::line_cycles);
    check(clip(12) == 0x1000U && (bus.read32(0x0400'0600U) & 0x0800'0000U) != 0, "SWAP_BUFFERS : la suite attend le V-Blank");
    machine.run_frame();
    machine.run_for(1000);
    check(clip(12) == 0 && (bus.read32(0x0400'0600U) & 0x0800'0000U) == 0, "après le V-Blank et 392 cycles : MTX_IDENTITY");

    // 23 matrices de 16 paramètres (391 mots) : la DMA les envoie par blocs
    // de 112 mots, chaque fois que le FIFO passe sous la moitié. Le moteur,
    // arrêté par SWAP_BUFFERS jusqu'au V-Blank, ne vide pas le FIFO : deux
    // blocs passent (224 mots, 210 entrées dont 4 dans le PIPE), puis la DMA
    // attend.
    constexpr std::uint32_t list = 0x0210'0000U;
    std::uint32_t at = list;
    for (std::uint32_t matrix = 1; matrix <= 23; ++matrix) {
        store(machine.hw.memory.main(at), 0x16, 4);  // MTX_LOAD_4x4
        at += 4;
        for (unsigned index = 0; index < 16; ++index, at += 4)
            store(machine.hw.memory.main(at), index == 12 ? matrix << 12U : (index % 5 == 0 ? 0x1000U : 0U), 4);
    }
    bus.write32(0x0400'00d4U, list);
    bus.write32(0x0400'00d8U, 0x0400'0400U);
    bus.write32(0x0400'0540U, 0);  // SWAP_BUFFERS
    bus.write32(0x0400'00dcU, 0xbc40'0000U | 391U);  // activée, mode 7, 32 bits, destination fixe
    check(machine.hw.dma9[3].enabled() && machine.hw.dma9[3].remaining == 391 - 224 &&
              ((bus.read32(0x0400'0600U) >> 16U) & 0x1ffU) == 206,
          "DMA de géométrie : deux blocs de 112 mots, puis attente sous la moitié du FIFO");
    machine.run_frame();
    check(clip(12) == 23U << 12U && !machine.hw.dma9[3].enabled() && machine.hw.dma9[3].current_source == at,
          "DMA de géométrie : toute la liste, puis canal arrêté");

    // 2049 triangles : la RAM des polygones déborde, DISP3DCNT bit 13 le dit
    // jusqu'à ce qu'on y écrive 1.
    bus.write32(0x0400'0440U, 0);  // projection
    bus.write32(0x0400'0454U, 0);
    bus.write32(0x0400'0440U, 1);  // position
    bus.write32(0x0400'0454U, 0);
    bus.write32(0x0400'04a4U, 0x001f'00c0U);  // POLYGON_ATTR : deux faces, opaque
    bus.write32(0x0400'0500U, 0);              // BEGIN_VTXS : triangles
    for (int triangle = 0; triangle < 2049; ++triangle)
        for (const auto xy : {0U, 0x800U, 0x0800'0000U}) {
            bus.write32(0x0400'048cU, xy);
            bus.write32(0x0400'048cU, 0);
        }
    machine.run_for(LcdTiming::line_cycles * 40);
    check((bus.read32(0x0400'0060U) & 0x2000U) != 0 && bus.read32(0x0400'0604U) == (2048U | (6144U << 16U)),
          "DISP3DCNT bit 13 : RAM pleine ; RAM_COUNT à 2048 et 6144");
    bus.write32(0x0400'0060U, 0x2000U);
    check((bus.read32(0x0400'0060U) & 0x2000U) == 0, "écrire 1 au bit 13 l'acquitte");
}

// La 3D jusqu'à l'écran : l'ARM9 envoie un triangle rouge et SWAP_BUFFERS ; le
// rendu de la ligne 214 passe en BG0 du moteur A (écran du bas), décalé par
// BG0HOFS.
void render_3d_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus9;
    const auto bottom = [&](unsigned x, unsigned y) { return machine.frame()[Hardware::screen_pixels + y * 256 + x]; };
    bus.write32(0x0400'0000U, 0x0001'0108U);  // DISPCNT : affichage normal, BG0 en 3D
    bus.write32(0x0400'0354U, 0x7fffU);       // CLEAR_DEPTH : le plus loin ; CLEAR_COLOR : alpha 0
    for (const auto mode : {0U, 1U}) {
        bus.write32(0x0400'0440U, mode);  // MTX_MODE, MTX_IDENTITY
        bus.write32(0x0400'0454U, 0);
    }
    bus.write32(0x0400'04a4U, 0x001f'00c0U);  // POLYGON_ATTR : deux faces, opaque
    bus.write32(0x0400'0500U, 0);              // BEGIN_VTXS : triangles
    bus.write32(0x0400'0480U, 0x001f);         // COLOR : rouge
    for (const auto xy : {0xf000'f000U, 0xf000'0800U, 0x0800'f000U}) {  // (-1, -1), (0,5, -1), (-1, 0,5)
        bus.write32(0x0400'048cU, xy);
        bus.write32(0x0400'048cU, 0);
    }
    bus.write32(0x0400'0540U, 0);  // SWAP_BUFFERS
    for (int frame = 0; frame < 3; ++frame) machine.run_frame();
    check(bottom(10, 180) == 0xffff'0000U && bottom(250, 10) != 0xffff'0000U, "triangle rouge en bas à gauche de l'écran du bas");
    check((bus.read32(0x0400'0320U) & 0x3fU) == 46 && bus.read32(0x0400'0354U) == 0, "RDLINES_COUNT lisible, CLEAR_DEPTH en écriture seule");
    bus.write32(0x0400'0010U, 256);  // BG0HOFS : la moitié transparente
    machine.run_frame();
    check(bottom(10, 180) != 0xffff'0000U, "BG0HOFS = 256 : la moitié transparente du calque 3D");
    bus.write32(0x0400'0010U, 512 - 100);  // l'image 100 points plus à droite
    machine.run_frame();
    check(bottom(110, 180) == 0xffff'0000U && bottom(10, 180) != 0xffff'0000U, "BG0HOFS = 412 : l'image décalée de 100 points");
    bus.write32(0x0400'0010U, 0);
    bus.write32(0x0400'0000U, 0x0001'0106U);  // mode 6 : BG0 en 3D sans le bit 3 (GBATEK)
    machine.run_frame();
    check(bottom(10, 180) == 0xffff'0000U, "mode 6 : BG0 est la 3D");
    bus.write32(0x0400'0000U, 0x0001'0100U);  // mode 0 sans le bit 3 : BG0 en texte
    machine.run_frame();
    check(bottom(10, 180) != 0xffff'0000U, "mode 0, bit 3 à 0 : BG0 en texte, pas la 3D");
}

// Triangle texturé : la banque A, remplie de vert par le LCDC, devient
// l'emplacement de texture 0 ; TEXIMAGE_PARAM choisit une texture directe.
void texture_3d_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus9;
    const auto bottom = [&](unsigned x, unsigned y) { return machine.frame()[Hardware::screen_pixels + y * 256 + x]; };
    bus.write8(0x0400'0240U, 0x80);  // VRAMCNT_A : LCDC
    for (unsigned texel = 0; texel < 64; ++texel) bus.write16(0x0680'0000U + texel * 2, 0x83e0U);
    bus.write8(0x0400'0240U, 0x83);           // VRAMCNT_A : textures, emplacement 0
    bus.write32(0x0400'0000U, 0x0001'0108U);  // DISPCNT : BG0 en 3D
    bus.write32(0x0400'0060U, 1);             // DISP3DCNT : textures
    bus.write32(0x0400'0354U, 0x7fffU);
    for (const auto mode : {0U, 1U}) {
        bus.write32(0x0400'0440U, mode);
        bus.write32(0x0400'0454U, 0);
    }
    bus.write32(0x0400'04a4U, 0x001f'00c0U);                         // POLYGON_ATTR : opaque, modulation
    bus.write32(0x0400'04a8U, (7U << 26U) | (1U << 16U) | (1U << 17U));  // TEXIMAGE_PARAM : directe, 8 × 8 répétée
    bus.write32(0x0400'0500U, 0);
    bus.write32(0x0400'0480U, 0x7fff);  // COLOR : blanc
    for (const auto xy : {0xf000'f000U, 0xf000'0800U, 0x0800'f000U}) {
        bus.write32(0x0400'048cU, xy);
        bus.write32(0x0400'048cU, 0);
    }
    bus.write32(0x0400'0540U, 0);
    for (int frame = 0; frame < 3; ++frame) machine.run_frame();
    check(bottom(10, 180) == 0xff00'ff00U, "triangle texturé par le bus de l'ARM9 : vert de la texture");
    bus.write32(0x0400'0060U, 0);  // DISP3DCNT : sans texture
    machine.run_frame();
    check(bottom(10, 180) == 0xffff'ffffU, "sans texture : la couleur du sommet");
}

// Capture par le bus de l'ARM9 : le fond rouge du moteur A va dans la banque
// A au LCDC, même pendant l'affichage de la VRAM ; le bit 31 retombe.
void capture_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus9;
    bus.write8(0x0400'0240U, 0x80);              // VRAMCNT_A : LCDC
    bus.write8(0x0400'0241U, 0x80);              // VRAMCNT_B : LCDC
    bus.write16(0x0500'0000U, 0x001f);           // fond : rouge
    bus.write32(0x0400'0000U, 0x0002'0000U | (1U << 18U));  // affichage de la VRAM, banque B
    bus.write32(0x0400'0064U, 0x8030'0000U);     // DISPCAPCNT : 256 × 192, source A, banque A
    check(bus.read32(0x0400'0064U) == 0x8030'0000U, "DISPCAPCNT lisible");
    for (int frame = 0; frame < 2; ++frame) machine.run_frame();
    check(bus.read16(0x0680'0000U + (100 * 256 + 50) * 2) == 0x801f && bus.read16(0x0680'0000U + (191 * 256 + 255) * 2) == 0x801f,
          "image composée du moteur A capturée en banque A, pendant l'affichage de la VRAM");
    check((bus.read32(0x0400'0064U) & 0x8000'0000U) == 0, "bit 31 retombé après la capture");
    bus.write16(0x0500'0000U, 0x03e0);  // fond vert, capture non relancée
    machine.run_frame();
    check(bus.read16(0x0680'0000U + (100 * 256 + 50) * 2) == 0x801f, "sans bit 31 : pas de nouvelle capture");
    // Source B en FIFO de la RAM principale : une ligne écrite par le CPU, prise à la ligne 0.
    bus.write32(0x0400'0000U, 0x0001'0000U);
    bus.write32(0x0400'0064U, 0xa230'0000U);  // 256 × 192, source B en FIFO, B seule
    for (unsigned word = 0; word < 128; ++word) bus.write32(0x0400'0068U, 0x7c00'7c00U);
    machine.run_frame();
    check(bus.read16(0x0680'0000U + 10 * 2) == 0xfc00 && bus.read16(0x0680'0000U + (1 * 256 + 10) * 2) == 0x8000,
          "capture de la FIFO : la ligne écrite, puis des points noirs");
}

// Boutons, couvercle et IRQ du clavier, lus par les bus des deux CPU
// (GBATEK, « GBA Keypad Input », « EXTKEYIN »).
void input_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus9 = machine.bus9;
    auto& bus7 = machine.bus7;
    const std::initializer_list<Button> keys{Button::a, Button::b,    Button::select, Button::start, Button::right,
                                             Button::left, Button::up, Button::down,   Button::r,     Button::l};
    unsigned bit = 0;
    bool all = true;
    for (const auto button : keys) {
        machine.set_button(button, true);
        all = all && bus9.read16(0x0400'0130U) == (0x3ffU & ~(1U << bit)) && bus7.read16(0x0400'0130U) == (0x3ffU & ~(1U << bit));
        machine.set_button(button, false);
        ++bit;
    }
    check(all && bus9.read16(0x0400'0130U) == 0x3ff, "KEYINPUT : A, B, Select, Start, croix, R, L en bits 0 à 9, lus par les deux CPU");
    machine.set_button(Button::x, true);
    machine.set_button(Button::debug, true);
    check(bus7.read16(0x0400'0136U) == 0x76 && bus9.read16(0x0400'0130U) == 0x3ff, "EXTKEYIN : X (bit 0), Debug (bit 3)");
    machine.set_button(Button::x, false);
    machine.set_button(Button::debug, false);
    machine.set_button(Button::y, true);
    check(bus7.read16(0x0400'0136U) == 0x7d, "EXTKEYIN : Y (bit 1)");
    machine.set_button(Button::y, false);

    const auto if9 = [&] { return bus9.read32(0x0400'0214U) & (1U << 12U); };
    const auto if7 = [&] { return bus7.read32(0x0400'0214U) & (1U << 12U); };
    const auto acknowledge = [&] {
        bus9.write32(0x0400'0214U, 1U << 12U);
        bus7.write32(0x0400'0214U, 1U << 12U);
    };
    bus9.write16(0x0400'0132U, 0xffff);
    check(bus9.read16(0x0400'0132U) == 0xc3ff, "KEYCNT : bits 10 à 13 inutilisés");
    bus9.write16(0x0400'0132U, 0x4003);  // A ou B
    machine.set_button(Button::a, true);
    check(if9() != 0 && if7() == 0, "KEYCNT de l'ARM9, OU : A appuyé, IRQ 12 de l'ARM9 seulement");
    acknowledge();
    machine.set_button(Button::a, true);
    machine.set_button(Button::x, true);
    check(if9() == 0, "même état, ou bouton hors KEYINPUT : pas de nouvelle IRQ");
    machine.set_button(Button::x, false);
    bus7.write16(0x0400'0132U, 0x4001);  // KEYCNT de l'ARM7 écrit pendant que A est appuyé
    check(if7() != 0 && if9() == 0, "KEYCNT écrit, condition vraie : IRQ du seul CPU qui l'écrit");
    acknowledge();
    machine.set_button(Button::a, false);
    bus9.write16(0x0400'0132U, 0xc003);  // A et B
    machine.set_button(Button::a, true);
    check(if9() == 0, "ET : A seul ne suffit pas");
    machine.set_button(Button::b, true);
    check(if9() != 0, "ET : A et B appuyés");
    acknowledge();
    bus9.write16(0x0400'0132U, 0xc000);  // ET, aucun bouton choisi
    machine.set_button(Button::l, true);
    bus9.write16(0x0400'0132U, 0x0003);  // IRQ coupée
    machine.set_button(Button::r, true);
    check(if9() == 0, "ET sans bouton choisi, ou bit 14 à 0 : pas d'IRQ");
    machine.set_button(Button::l, false);
    machine.set_button(Button::r, false);
    machine.set_button(Button::a, false);
    machine.set_button(Button::b, false);
    acknowledge();
    bus7.write16(0x0400'0132U, 0x4200);  // ARM7 : L
    machine.set_button(Button::l, true);
    check(if7() != 0 && if9() == 0, "bouton appuyé : IRQ 12 de l'ARM7 selon son KEYCNT (L, bit 9)");
    acknowledge();
    bus9.write16(0x0400'0132U, 0x4200);  // KEYCNT de l'ARM9 écrit, L appuyé
    check(if9() != 0 && if7() == 0, "KEYCNT de l'ARM9 écrit : IRQ de l'ARM9 seul, pas de l'ARM7");

    const auto hinge = [&] { return bus7.read32(0x0400'0214U) & (1U << 22U); };
    machine.set_lid_closed(true);
    check((bus7.read16(0x0400'0136U) & 0x80U) != 0 && hinge() == 0, "couvercle fermé : EXTKEYIN bit 7, pas d'IRQ");
    machine.set_lid_closed(false);
    check((bus7.read16(0x0400'0136U) & 0x80U) == 0 && hinge() != 0, "couvercle ouvert : IRQ 22 de l'ARM7");
    bus7.write32(0x0400'0214U, 1U << 22U);
    machine.set_lid_closed(false);
    check(hinge() == 0, "déjà ouvert : pas de nouvelle IRQ");
}

// Une machine qui en remplace une autre reprend ses tampons de RAM principale
// et de DTCM, avec son propre contenu : l'hôte garde les mêmes adresses, et
// la machine continue comme si de rien n'était.
void take_memory_test(const std::vector<std::uint8_t>& rom, const Machine& original, const std::vector<std::uint8_t>& saved) {
    Machine previous{rom};
    const auto* ram = previous.main_ram().data();
    const auto* dtcm = previous.dtcm().data();
    Machine replacement{rom};
    replacement.reuse_rom_hash(original);
    replacement.load_state(saved);
    Machine witness{rom};
    witness.reuse_rom_hash(original);
    witness.load_state(saved);
    replacement.take_memory_of(previous);
    check(replacement.main_ram().data() == ram && replacement.dtcm().data() == dtcm && replacement.main_ram().size() == 4U << 20U &&
              replacement.dtcm().size() == 16U * 1024U,
          "machine de remplacement : mêmes tampons pour l'hôte");
    check(replacement.save_state() == saved, "machine de remplacement : son propre contenu, recopié");
    replacement.run_frame();
    witness.run_frame();
    check(replacement.save_state() == witness.save_state() && replacement.frame() == witness.frame(),
          "machine de remplacement : la même suite qu'une machine qui garde ses tampons");
}

// L'empreinte se reprend d'une machine sur la même ROM, jamais d'une autre.
void rom_hash_test(const std::vector<std::uint8_t>& rom, const Machine& original, const std::vector<std::uint8_t>& saved) {
    Machine same{rom};
    same.reuse_rom_hash(original);
    same.load_state(saved);
    check(same.save_state() == saved, "empreinte reprise sur la même ROM : état relu");
    Machine other{test_rom("ABCD")};
    other.reuse_rom_hash(original);
    bool refused = false;
    try {
        other.load_state(saved);
    } catch (const ravenemu::SaveStateError&) {
        refused = true;
    }
    check(refused, "empreinte d'une autre ROM jamais reprise : état refusé");
    // Une machine sur la ROM partagée d'une autre : rien de recopié ni comparé.
    Machine shared{original.hw.card.shared_rom()};
    shared.reuse_rom_hash(original);
    shared.load_state(saved);
    check(shared.hw.card.rom().data() == original.hw.card.rom().data() && shared.save_state() == saved,
          "ROM partagée : la même en mémoire, empreinte reprise, état relu");
}

// États instantanés : une machine active (deux CPU, timer, son, 3D, bouton,
// crayon), sauvée au milieu d'une image et rechargée dans une machine neuve,
// continue exactement comme l'originale.
void state_test() {
    const auto rom = test_rom();
    Machine original{rom};
    auto& bus9 = original.bus9;
    auto& bus7 = original.bus7;
    bus9.write32(0x0400'0100U, 0x00c1'ff00U);  // TM0 de l'ARM9 : F/64, IRQ, recharge FF00h
    bus7.write32(0x0400'0500U, 0x807fU);       // SOUNDCNT : son, volume maximal
    bus7.write16(0x0400'0488U, 0xfc00U);       // SOUND8TMR
    bus7.write32(0x0400'0480U, 0xe340'007fU);  // SOUND8CNT : PSG, rapport 3, centre, volume 127, départ
    bus9.write32(0x0400'0000U, 0x0001'0108U);  // DISPCNT : BG0 en 3D
    bus9.write32(0x0400'0354U, 0x7fffU);
    for (const auto mode : {0U, 1U}) {
        bus9.write32(0x0400'0440U, mode);
        bus9.write32(0x0400'0454U, 0);
    }
    bus9.write32(0x0400'04a4U, 0x001f'00c0U);
    bus9.write32(0x0400'0500U, 0);
    bus9.write32(0x0400'0480U, 0x001f);
    for (const auto xy : {0xf000'f000U, 0xf000'0800U, 0x0800'f000U}) {
        bus9.write32(0x0400'048cU, xy);
        bus9.write32(0x0400'048cU, 0);
    }
    bus9.write32(0x0400'0540U, 0);
    original.set_button(Button::a, true);
    original.set_touch(true, 100, 50);
    original.run_frame();
    original.run_frame();
    original.run_for(12'345);  // au milieu d'une ligne
    const auto saved = original.save_state();
    original.audio().clear();
    Machine copy{rom};
    copy.load_state(saved);
    check(copy.save_state() == saved, "état relu puis réécrit : les mêmes octets");
    for (int frame = 0; frame < 3; ++frame) {
        original.run_frame();
        copy.run_frame();
    }
    original.run_for(777);
    copy.run_for(777);
    check(original.frame() == copy.frame() && !original.audio().empty() && original.audio() == copy.audio(),
          "après rechargement : mêmes images et même son");
    check(original.save_state() == copy.save_state(), "après rechargement : la machine continue à l'identique");

    const auto rejects = [&](std::vector<std::uint8_t> bytes, const std::vector<std::uint8_t>& other_rom) {
        Machine target{other_rom};
        try {
            target.load_state(bytes);
        } catch (const ravenemu::SaveStateError&) {
            return true;
        }
        return false;
    };
    auto bad = saved;
    bad[0] ^= 1U;
    auto version = saved;
    version[5] ^= 1U;
    auto console = saved;
    console[6] = 2;  // GBA
    auto truncated = saved;
    truncated.pop_back();
    auto longer = saved;
    longer.push_back(0);
    check(rejects(bad, rom) && rejects(version, rom) && rejects(console, rom), "en-tête refusé : signature, version, console");
    check(rejects(saved, test_rom("ABCD")), "état d'une autre ROM refusé (empreinte SHA-256)");
    check(rejects(truncated, rom) && rejects(longer, rom), "état tronqué ou trop long refusé");
    rom_hash_test(rom, original, saved);
    take_memory_test(rom, original, saved);
}


// L'ARM9 donne la banque A au LCDC, la remplit de rouge et l'affiche (mode 2).
void video_test() {
    const std::initializer_list<std::uint32_t> program{
        0xe3a00301U,  // mov r0, #0x04000000
        0xe3a01080U,  // mov r1, #0x80
        0xe5c01240U,  // strb r1, [r0, #0x240]     ; VRAMCNT_A : LCDC
        0xe3a01802U,  // mov r1, #0x00020000
        0xe5801000U,  // str r1, [r0]              ; DISPCNT : affichage de la VRAM A
        0xe3a0251aU,  // mov r2, #0x06800000
        0xe3a0301fU,  // mov r3, #0x1f
        0xe1833803U,  // orr r3, r3, r3, lsl #16
        0xe3a04906U,  // mov r4, #0x18000
        // .Lfill:
        0xe4823004U,  // str r3, [r2], #4
        0xe2544004U,  // subs r4, r4, #4
        0x1afffffcU,  // bne .Lfill
        0xeafffffeU,  // b .
    };
    Machine machine{test_rom("####", program, {0xeafffffeU})};
    machine.run_frame();
    machine.run_frame();
    const auto& frame = machine.frame();
    check(frame.size() == 2 * Hardware::screen_pixels, "deux écrans de 256 × 192");
    check(frame[Hardware::screen_pixels] == 0xffff'0000U && frame.back() == 0xffff'0000U,
          "moteur A sur l'écran du bas : la VRAM rouge");
    check(frame[0] == 0xffff'ffffU, "moteur B éteint : écran du haut blanc");
}

void two_processors_test() {
    Machine machine{test_rom()};
    for (int frame = 0; frame < 4; ++frame) machine.run_frame();
    check(main_word(machine, results) == 42, "IPC : l'ARM7 renvoie la valeur de l'ARM9 augmentée de 1");
    check(main_word(machine, results + 4) == 14 && main_word(machine, results + 8) == 2, "diviseur matériel : 100 / 7");
    check(main_word(machine, results + 0x10) == static_cast<std::uint32_t>(-14) &&
              main_word(machine, results + 0x14) == static_cast<std::uint32_t>(-2) &&
              main_word(machine, results + 0x18) == 14,
          "Div du BIOS de l'ARM7 : quotient, reste, valeur absolue");
    const auto frames = main_word(machine, results + 0x0c);
    check(frames >= 2 && frames <= 4, "VBlankIntrWait : une image comptée par V-Blank");
    machine.run_frame();
    check(main_word(machine, results + 0x0c) == frames + 1, "une image de plus après un V-Blank de plus");
    check(machine.bios9.unsupported == 0 && machine.bios7.unsupported == 0, "aucune SWI inconnue");
    check(machine.hw.now >= 4 * LcdTiming::frame_cycles, "temps écoulé");
}

void refused_rom_test() {
    auto rom = test_rom("ABCE");
    rom.resize(0x8000);
    put32(rom, 0x20, 0x4000);  // ARM9 en zone sécurisée, au contenu chiffré
    rom[0x4000] = 0x12;
    const auto crc = crc16(std::span<const std::uint8_t>{rom}.first(0x15e));
    rom[0x15e] = static_cast<std::uint8_t>(crc);
    rom[0x15f] = static_cast<std::uint8_t>(crc >> 8U);
    expect_failure<CartridgeError>([&] { Machine machine{rom}; }, "zone sécurisée chiffrée acceptée");
}

// DMA de l'ARM9, pilotée par ses registres depuis le bus : copie immédiate,
// remplissage par DMA0FILL, départ au V-Blank avec IRQ, TCM contournées.
void dma_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    auto& bus = machine.bus9;
    auto& memory = machine.hw.memory;
    for (std::uint32_t index = 0; index < 16; ++index) store(memory.main(0x0210'0000U + index * 4), index * 3, 4);
    bus.write32(0x0400'00d4U, 0x0210'0000U);
    bus.write32(0x0400'00d8U, 0x0211'0000U);
    bus.write32(0x0400'00dcU, 0x8400'0010U);  // activée, 32 bits, immédiate, 16 mots
    check(main_word(machine, 0x0211'003cU) == 45 && (bus.read32(0x0400'00dcU) & 0x8000'0000U) == 0,
          "DMA immédiate : copie, puis canal désactivé");
    bus.write32(0x0400'00e0U, 0xcafe'babeU);
    bus.write32(0x0400'00b0U, 0x0400'00e0U);
    bus.write32(0x0400'00b4U, 0x0212'0000U);
    bus.write32(0x0400'00b8U, 0x8500'0008U);  // source fixe
    check(main_word(machine, 0x0212'0000U) == 0xcafe'babeU && main_word(machine, 0x0212'001cU) == 0xcafe'babeU,
          "remplissage par DMA0FILL");
    bus.write32(0x0400'00bcU, 0x0210'0000U);
    bus.write32(0x0400'00c0U, 0x0213'0000U);
    bus.write32(0x0400'00c4U, 0xcc00'0004U);  // V-Blank, IRQ
    check(main_word(machine, 0x0213'0004U) == 0, "DMA de V-Blank : en attente");
    machine.run_frame();
    check(main_word(machine, 0x0213'0004U) == 3 && (machine.hw.irq9.flags() & (1U << (irq::dma0 + 1))) != 0,
          "DMA de V-Blank : copie et IRQ");
    bus.write32(0x0400'00d4U, 0x0210'0004U);  // le mot 3
    bus.write32(0x0400'00d8U, 0x027c'0000U);  // sous la DTCM
    bus.write32(0x0400'00dcU, 0x8400'0001U);
    check(load(memory.main(0x027c'0000U), 4) == 3 && load(machine.hw.cp15.dtcm(0x027c'0000U), 4) == 0 &&
              bus.peek(0x027c'0000U, 4) == 0,
          "la DMA écrit en RAM principale, pas dans la DTCM");
    auto& bus7 = machine.bus7;
    bus7.write32(0x0400'00d4U, 0x0210'0000U);
    bus7.write32(0x0400'00d8U, 0x0214'0000U);
    bus7.write32(0x0400'00dcU, 0x8400'0004U);
    check(main_word(machine, 0x0214'000cU) == 9, "DMA immédiate de l'ARM7");
}

// Le slot de la cartouche est à l'ARM9 après le démarrage ; EXMEMCNT bit 11
// le donne à l'ARM7 (GBATEK, « DS Memory Control »). L'autre CPU lit 0.
void card_owner_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    const auto control = machine.hw.card.read(0x04, 0);
    check(control != 0 && machine.bus9.read32(0x0400'01a4U) == control && machine.bus7.read32(0x0400'01a4U) == 0,
          "ROMCTRL vu par l'ARM9 seul après le démarrage");
    machine.bus9.write32(0x0400'0204U, 0x6800U);  // EXMEMCNT : bit 11
    check(machine.bus9.read32(0x0400'01a4U) == 0 && machine.bus7.read32(0x0400'01a4U) == control,
          "EXMEMCNT bit 11 : le slot passe à l'ARM7");
    machine.bus9.write32(0x0400'01a4U, 0);
    check(machine.hw.card.read(0x04, 0) == control, "écriture de l'ARM9 sans le slot : ignorée");
}

// Slot GBA vide, à son propriétaire (EXMEMCNT bit 7 : 0 pour l'ARM9, 1 pour
// l'ARM7) : la ROM rend l'adresse / 2 par demi-mot, la RAM des 0xFF ; l'autre
// CPU lit des 0. Les trois largeurs d'accès.
void empty_gba_slot_test() {
    Machine machine{test_rom("####", {0xeafffffeU}, {0xeafffffeU})};
    const auto reads = [&](bool arm7, std::uint32_t address, unsigned width) {
        if (arm7) return width == 1 ? machine.bus7.read8(address) : width == 2 ? machine.bus7.read16(address) : machine.bus7.read32(address);
        return width == 1 ? machine.bus9.read8(address) : width == 2 ? machine.bus9.read16(address) : machine.bus9.read32(address);
    };
    for (const bool arm7_owner : {false, true}) {
        machine.bus9.write16(0x0400'0204U, arm7_owner ? 0x0080U : 0U);
        for (const bool arm7 : {false, true}) {
            const bool owner = arm7 == arm7_owner;
            // 0x08001235 : demi-mots 0x091A et 0x091B ; octet impair, poids fort.
            const bool rom_ok = reads(arm7, 0x0800'1235U, 1) == (owner ? 0x09U : 0U) &&
                                reads(arm7, 0x0800'1234U, 2) == (owner ? 0x091aU : 0U) &&
                                reads(arm7, 0x0800'1234U, 4) == (owner ? 0x091b'091aU : 0U);
            const bool ram_ok = reads(arm7, 0x0a00'0001U, 1) == (owner ? 0xffU : 0U) &&
                                reads(arm7, 0x0a00'0002U, 2) == (owner ? 0xffffU : 0U) &&
                                reads(arm7, 0x0a00'0004U, 4) == (owner ? 0xffff'ffffU : 0U);
            check(rom_ok && ram_ok, "slot GBA vide : adresse / 2 en ROM, 0xFF en RAM, 0 hors propriétaire");
        }
    }
}

// Programmes du test des décompressions par fonctions de rappel : ils
// remplissent la structure des fonctions, puis appellent les SWI.
const std::initializer_list<std::uint32_t> callback_arm9_program{
    0xe3a07622U,  // mov r7, #0x02200000
    0xe28f40d4U,  // adr r4, .Lcallbacks
    0xe28f00acU,  // adr r0, .Lopen
    0xe5840000U,  // str r0, [r4]
    0xe28f00c4U,  // adr r0, .Lget8
    0xe2800001U,  // add r0, r0, #1           ; Get_8bit en Thumb
    0xe5840008U,  // str r0, [r4, #8]
    0xe28f00a0U,  // adr r0, .Lget32
    0xe5840010U,  // str r0, [r4, #16]
    0xe3a00621U,  // mov r0, #0x02100000
    0xe3a01623U,  // mov r1, #0x02300000
    0xe1a03004U,  // mov r3, r4
    0xef120000U,  // swi #0x120000          ; LZ77 par fonctions de rappel
    0xe5870000U,  // str r0, [r7]
    0xe3a00621U,  // mov r0, #0x02100000
    0xe3800a01U,  // orr r0, r0, #0x1000
    0xe3a01623U,  // mov r1, #0x02300000
    0xe3811a01U,  // orr r1, r1, #0x1000
    0xe1a03004U,  // mov r3, r4
    0xef150000U,  // swi #0x150000          ; RL
    0xe5870004U,  // str r0, [r7, #4]
    0xe3a00621U,  // mov r0, #0x02100000
    0xe3800a02U,  // orr r0, r0, #0x2000
    0xe3a01623U,  // mov r1, #0x02300000
    0xe3811a02U,  // orr r1, r1, #0x2000
    0xe3a02785U,  // mov r2, #0x02140000
    0xe1a03004U,  // mov r3, r4
    0xef130000U,  // swi #0x130000          ; Huffman, arbre recopié à 0x02140000
    0xe5870008U,  // str r0, [r7, #8]
    0xe28f0050U,  // adr r0, .Lclose
    0xe5840004U,  // str r0, [r4, #4]         ; Close : -3
    0xe3a00621U,  // mov r0, #0x02100000
    0xe3800a01U,  // orr r0, r0, #0x1000
    0xe3a01623U,  // mov r1, #0x02300000
    0xe3811a03U,  // orr r1, r1, #0x3000
    0xe1a03004U,  // mov r3, r4
    0xef150000U,  // swi #0x150000
    0xe587000cU,  // str r0, [r7, #12]
    0xe28f0034U,  // adr r0, .Lrefuse
    0xe5840000U,  // str r0, [r4]              ; Open : -5
    0xe3a00621U,  // mov r0, #0x02100000
    0xe3a01623U,  // mov r1, #0x02300000
    0xe3811901U,  // orr r1, r1, #0x4000
    0xe1a03004U,  // mov r3, r4
    0xef120000U,  // swi #0x120000
    0xe5870010U,  // str r0, [r7, #16]
    0xeafffffeU,  // b .
    // .Lopen:
    0xe5900000U,  // ldr r0, [r0]
    0xe12fff1eU,  // bx lr
    // .Lget32:
    0xe5900000U,  // ldr r0, [r0]
    0xe12fff1eU,  // bx lr
    // .Lclose:
    0xe3e00002U,  // mvn r0, #2
    0xe12fff1eU,  // bx lr
    // .Lrefuse:
    0xe3e00004U,  // mvn r0, #4
    0xe12fff1eU,  // bx lr
    // .Lget8:
    0x47707800U,  // ldrb r0, [r0] ; bx lr      (Thumb)
    // .Lcallbacks:
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
};

const std::initializer_list<std::uint32_t> callback_arm7_program{
    0xe3a07622U,  // mov r7, #0x02200000
    0xe3877c01U,  // orr r7, r7, #0x100
    0xe28f4038U,  // adr r4, .Lcallbacks
    0xe28f0024U,  // adr r0, .Lopen
    0xe5840000U,  // str r0, [r4]
    0xe28f0024U,  // adr r0, .Lget8
    0xe5840008U,  // str r0, [r4, #8]
    0xe3a00621U,  // mov r0, #0x02100000
    0xe3a01623U,  // mov r1, #0x02300000
    0xe3811a05U,  // orr r1, r1, #0x5000
    0xe1a03004U,  // mov r3, r4
    0xef120000U,  // swi #0x120000          ; LZ77 sur l'ARM7 (ARMv4T)
    0xe5870000U,  // str r0, [r7]
    0xeafffffeU,  // b .
    // .Lopen:
    0xe5900000U,  // ldr r0, [r0]
    0xe12fff1eU,  // bx lr
    // .Lget8:
    0xe5d00000U,  // ldrb r0, [r0]
    0xe12fff1eU,  // bx lr
    // .Lcallbacks:
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
    0x00000000U,  // .word 0
};

// Décompressions par fonctions de rappel (SWI 12h, 13h, 15h), exécutées par
// le code ARM du BIOS de RavenCore. Les fonctions du jeu lisent la mémoire ;
// Get_8bit est en Thumb sur l'ARM9. Données compressées écrites à la main
// d'après GBATEK (« BIOS Decompression Functions »).
void callback_decompression_test() {
    Machine machine{test_rom("####", callback_arm9_program, callback_arm7_program)};
    const auto put = [&](std::uint32_t address, std::initializer_list<std::uint8_t> bytes) {
        for (const auto byte : bytes) *machine.hw.memory.main(address++) = byte;
    };
    // LZ77, 10 octets : « ABC », copie de 6 octets à 3 en arrière, « D ».
    put(0x0210'0000U, {0x10, 0x0a, 0x00, 0x00, 0x10, 'A', 'B', 'C', 0x30, 0x02, 'D'});
    // RL, 8 octets : 3 octets tels quels, puis « Q » répété 5 fois.
    put(0x0210'1000U, {0x30, 0x08, 0x00, 0x00, 0x02, 'x', 'y', 'z', 0x82, 'Q'});
    // Huffman sur 8 bits, 8 octets : racine (nœud 0 « A », nœud 1 vers « B » et
    // « C »), codes A = 0, B = 10, C = 11 ; « ABACABAA » = 01001101000.
    put(0x0210'2000U, {0x28, 0x08, 0x00, 0x00, 0x03, 0x80, 'A', 0xc0, 'B', 'C', 0x00, 0x00, 0x00, 0x00, 0x00, 0x4d});
    machine.run_frame();
    machine.run_frame();
    const auto text = [&](std::uint32_t address, std::size_t length) {
        return std::string{reinterpret_cast<const char*>(machine.hw.memory.main(address)), length};
    };
    const auto result = [&](unsigned index) { return main_word(machine, results + index * 4); };
    check(result(0) == 10 && text(0x0230'0000U, 10) == "ABCABCABCD", "LZ77 par fonctions de rappel, écrit par demi-mots");
    check(result(1) == 8 && text(0x0230'1000U, 8) == "xyzQQQQQ", "RL par fonctions de rappel");
    check(result(2) == 8 && text(0x0230'2000U, 8) == "ABACABAA", "Huffman par fonctions de rappel");
    check(*machine.hw.memory.main(0x0214'0000U) == 3 && *machine.hw.memory.main(0x0214'0003U) == 0xc0,
          "Huffman : arbre recopié dans le tampon de r2");
    check(result(3) == static_cast<std::uint32_t>(-3) && text(0x0230'3000U, 8) == "xyzQQQQQ",
          "Close rend son code d'erreur, après la décompression");
    check(result(4) == static_cast<std::uint32_t>(-5) && main_word(machine, 0x0230'4000U) == 0,
          "Open refuse : code d'erreur, rien d'écrit");
    check(main_word(machine, results + 0x100) == 10 && text(0x0230'5000U, 10) == "ABCABCABCD", "LZ77 sur l'ARM7");
    check(machine.bios9.unsupported == 0 && machine.bios7.unsupported == 0, "aucune SWI inconnue");
}

} // namespace

int main() {
    direct_boot_test();
    user_settings_test();
    sound_bias_test();
    main_memory_display_test();
    rtc_interrupt_test();
    geometry_machine_test();
    render_3d_test();
    texture_3d_test();
    capture_test();
    input_test();
    state_test();
    video_test();
    dma_test();
    two_processors_test();
    refused_rom_test();
    card_owner_test();
    empty_gba_slot_test();
    callback_decompression_test();
    return 0;
}
