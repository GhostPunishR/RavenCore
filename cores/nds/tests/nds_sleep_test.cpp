#include "machine/machine.hpp"
#include "ravenemu/core.hpp"

#include "check.hpp"
#include "test_rom.hpp"

#include <cstdint>
#include <initializer_list>
#include <vector>

/**
 * Veille du DS (GBATEK, « HALTCNT », « BIOS Halt Functions ») : HALTCNT en
 * mode 3, SWI Sleep (07h) et CustomHalt (1Fh) de l'ARM7 arrêtent toute la
 * machine jusqu'à ce que IE ET IF de l'ARM7 ne soit plus nul. Programmes
 * assemblés par llvm-mc, source en commentaire ; l'ARM9 compte sans fin,
 * l'ARM7 dort et compte ses réveils.
 */
namespace {

using namespace ravenemu::nds;
using namespace ravenemu::nds::testing;
using ravenemu::testing::check;
using ravenemu::testing::expect_failure;

constexpr std::uint32_t wakes = 0x0220'0000U;    // réveils comptés par l'ARM7
constexpr std::uint32_t counter = 0x0220'0004U;  // compteur de l'ARM9
constexpr auto samples_per_frame = LcdTiming::frame_cycles / Sound::cycles_per_sample;

const std::initializer_list<std::uint32_t> arm9_counting{
    0xe3a00622U,  // mov r0, #0x02200000
    0xe3a01000U,  // mov r1, #0
    // .Lloop:
    0xe2811001U,  // add r1, r1, #1
    0xe5801004U,  // str r1, [r0, #4]
    0xeafffffcU,  // b .Lloop
};

// IE : couvercle (IRQ 22) ; Sleep, acquittement, réveil compté, et de nouveau.
const std::initializer_list<std::uint32_t> arm7_sleep_on_lid{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03501U,  // mov r3, #0x400000
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xe3a04622U,  // mov r4, #0x02200000
    // .Lsleep:
    0xef070000U,  // swi #0x070000              ; Sleep
    0xe5823214U,  // str r3, [r2, #0x214]       ; acquitte IF
    0xe5945000U,  // ldr r5, [r4]
    0xe2855001U,  // add r5, r5, #1
    0xe5845000U,  // str r5, [r4]
    0xeafffff9U,  // b .Lsleep
};

// Le même, après une attente d'environ une demi-image.
const std::initializer_list<std::uint32_t> arm7_late_sleep{
    0xe3a00801U,  // mov r0, #0x10000
    // .Ldelay:
    0xe2500001U,  // subs r0, r0, #1
    0x1afffffdU,  // bne .Ldelay
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03501U,  // mov r3, #0x400000
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xe3a04622U,  // mov r4, #0x02200000
    // .Lsleep:
    0xef070000U,  // swi #0x070000              ; Sleep
    0xe5823214U,  // str r3, [r2, #0x214]       ; acquitte IF
    0xe5945000U,  // ldr r5, [r4]
    0xe2855001U,  // add r5, r5, #1
    0xe5845000U,  // str r5, [r4]
    0xeafffff9U,  // b .Lsleep
};

// IE : couvercle ; Sleep, acquittement, réveil compté, puis plus de veille.
const std::initializer_list<std::uint32_t> arm7_sleep_once{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03501U,  // mov r3, #0x400000
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xef070000U,  // swi #0x070000              ; Sleep
    0xe5823214U,  // str r3, [r2, #0x214]       ; acquitte IF
    0xe3a04622U,  // mov r4, #0x02200000
    0xe3a03001U,  // mov r3, #1
    0xe5843000U,  // str r3, [r4]
    0xeafffffeU,  // b .
};

// Le même, réveillé par l'horloge (IRQ 7).
const std::initializer_list<std::uint32_t> arm7_sleep_on_rtc{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03080U,  // mov r3, #0x80
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xe3a04622U,  // mov r4, #0x02200000
    // .Lsleep:
    0xef070000U,  // swi #0x070000              ; Sleep
    0xe5823214U,  // str r3, [r2, #0x214]       ; acquitte IF
    0xe5945000U,  // ldr r5, [r4]
    0xe2855001U,  // add r5, r5, #1
    0xe5845000U,  // str r5, [r4]
    0xeafffff9U,  // b .Lsleep
};

// IE : clavier (IRQ 12), KEYCNT de l'ARM7 : A, IRQ permise ; HALTCNT = C0h.
const std::initializer_list<std::uint32_t> arm7_haltcnt{
    0xe3a02301U,  // mov r2, #0x04000000
    0xe3a03a01U,  // mov r3, #0x1000
    0xe5823210U,  // str r3, [r2, #0x210]       ; IE
    0xe3a03101U,  // mov r3, #0x40000000
    0xe3833801U,  // orr r3, r3, #0x10000
    0xe5823130U,  // str r3, [r2, #0x130]       ; KEYCNT = 4001h
    0xe3a030c0U,  // mov r3, #0xc0
    0xe5c23301U,  // strb r3, [r2, #0x301]      ; HALTCNT : veille
    0xe3a04622U,  // mov r4, #0x02200000
    0xe3a03001U,  // mov r3, #1
    0xe5843000U,  // str r3, [r4]
    0xeafffffeU,  // b .
};

// CustomHalt : 80h (Halt), acquittement, puis C0h (veille).
const std::initializer_list<std::uint32_t> arm7_custom_halt{
    0xe3a00301U,  // mov r0, #0x04000000
    0xe3a03501U,  // mov r3, #0x400000
    0xe5803210U,  // str r3, [r0, #0x210]       ; IE
    0xe3a02080U,  // mov r2, #0x80
    0xef1f0000U,  // swi #0x1f0000              ; CustomHalt : Halt
    0xe5803214U,  // str r3, [r0, #0x214]       ; acquitte IF
    0xe3a020c0U,  // mov r2, #0xc0
    0xef1f0000U,  // swi #0x1f0000              ; CustomHalt : veille
    0xe3a04622U,  // mov r4, #0x02200000
    0xe3a03001U,  // mov r3, #1
    0xe5843000U,  // str r3, [r4]
    0xeafffffeU,  // b .
};

// CustomHalt : 40h (mode GBA, non modélisé), puis 00h (rien).
const std::initializer_list<std::uint32_t> arm7_custom_other{
    0xe3a02040U,  // mov r2, #0x40
    0xef1f0000U,  // swi #0x1f0000
    0xe3a02000U,  // mov r2, #0
    0xef1f0000U,  // swi #0x1f0000
    0xe3a04622U,  // mov r4, #0x02200000
    0xe3a03001U,  // mov r3, #1
    0xe5843000U,  // str r3, [r4]
    0xeafffffeU,  // b .
};

void toggle_lid(Machine& machine) {
    machine.set_lid_closed(true);
    machine.set_lid_closed(false);
}

// SWI Sleep : rien n'avance, l'hôte reçoit du silence ; le couvercle ouvert
// réveille l'ARM7.
void sleep_test() {
    Machine machine{build_test_rom("####", arm9_counting, arm7_sleep_on_lid)};
    machine.run_frame();
    check(machine.asleep() && main_word(machine, wakes) == 0 && main_word(machine, counter) != 0,
          "SWI Sleep : la console dort, l'ARM9 a tourné avant");
    const auto entry = machine.audio().size() / 2;
    check(entry + 1 >= samples_per_frame && entry <= samples_per_frame + 1,
          "l'image où la console s'endort dure une image pour l'hôte");
    const auto now = machine.hw.now;
    const auto count = main_word(machine, counter);
    const auto frames = machine.hw.lcd.frames();
    const auto image = machine.frame();
    machine.audio().clear();
    machine.run_frame();
    check(machine.hw.now == now && main_word(machine, counter) == count && machine.hw.lcd.frames() == frames &&
              machine.frame() == image,
          "en veille : ni le temps, ni l'ARM9, ni les écrans n'avancent");
    check(machine.audio() == std::vector<std::int16_t>(2 * samples_per_frame, 0), "en veille : une image de silence");
    machine.audio().clear();
    machine.run_for(LcdTiming::frame_cycles);
    check(machine.hw.now == now && machine.audio().empty(), "run_for s'arrête aussi");
    machine.set_lid_closed(true);
    machine.run_frame();
    check(machine.asleep() && main_word(machine, wakes) == 0, "couvercle fermé : toujours en veille");
    machine.set_lid_closed(false);
    machine.run_frame();
    check(main_word(machine, wakes) == 1 && main_word(machine, counter) > count && machine.hw.now > now,
          "couvercle ouvert : IRQ 22, l'ARM7 se réveille, l'ARM9 reprend");
    check(machine.asleep(), "l'ARM7 se rendort");

    Machine pending{build_test_rom("####", arm9_counting, arm7_sleep_on_lid)};
    toggle_lid(pending);
    pending.run_frame();
    check(main_word(pending, wakes) == 1 && pending.asleep(), "IE ET IF déjà non nul : la veille finit aussitôt");
}

// Entrée en veille au milieu d'une image, ou avec une IRQ déjà en attente.
void entry_test() {
    Machine late{build_test_rom("####", arm9_counting, arm7_late_sleep)};
    const auto start = late.hw.now;
    late.run_frame();
    const auto awake = late.hw.now - start;
    const auto samples = late.audio().size() / 2;
    check(late.asleep() && awake > LcdTiming::frame_cycles / 4 && awake < LcdTiming::frame_cycles * 3 / 4,
          "l'ARM7 s'endort au milieu de l'image");
    check(samples + 1 >= samples_per_frame && samples <= samples_per_frame + 1,
          "le reste de l'image passe en veille : une image de son en tout");

    Machine once{build_test_rom("####", arm9_counting, arm7_sleep_once)};
    toggle_lid(once);
    once.run_frame();
    const auto count = main_word(once, counter);
    once.run_frame();
    check(main_word(once, wakes) == 1 && !once.asleep() && main_word(once, counter) > count,
          "IE ET IF déjà non nul : le jeu qui ne se rendort pas continue");
}

// HALTCNT en mode 3, réveil par le clavier selon KEYCNT.
void haltcnt_test() {
    Machine machine{build_test_rom("####", arm9_counting, arm7_haltcnt)};
    machine.run_frame();
    check(machine.asleep() && main_word(machine, wakes) == 0, "HALTCNT = C0h : veille");
    machine.set_button(Button::b, true);
    machine.run_frame();
    check(machine.asleep(), "B, hors de KEYCNT : toujours en veille");
    machine.set_button(Button::a, true);
    machine.run_frame();
    check(!machine.asleep() && main_word(machine, wakes) == 1, "A, choisi par KEYCNT : IRQ 12, réveil");
}

// CustomHalt : r2 écrit dans HALTCNT.
void custom_halt_test() {
    Machine machine{build_test_rom("####", arm9_counting, arm7_custom_halt)};
    machine.run_frame();
    const auto count = main_word(machine, counter);
    check(!machine.asleep() && machine.hw.arm7_halted, "CustomHalt(80h) : Halt seulement");
    machine.run_frame();
    check(main_word(machine, counter) > count, "en Halt, l'ARM9 continue");
    toggle_lid(machine);
    machine.run_frame();
    check(machine.asleep() && main_word(machine, wakes) == 0, "CustomHalt(C0h) : veille");
    toggle_lid(machine);
    machine.run_frame();
    check(!machine.asleep() && main_word(machine, wakes) == 1, "couvercle ouvert : réveil");

    Machine other{build_test_rom("####", arm9_counting, arm7_custom_other)};
    other.run_frame();
    check(!other.asleep() && !other.hw.arm7_halted && main_word(other, wakes) == 1 && other.bios7.unsupported == 1,
          "CustomHalt(40h) : mode GBA non modélisé ; 00h : rien");
}

// L'horloge temps réel continue pendant la veille, et son interruption de
// début de minute réveille l'ARM7.
void clock_test() {
    Machine machine{build_test_rom("####", arm9_counting, arm7_sleep_on_rtc)};
    auto& bus = machine.bus7;
    const auto lines = [&](std::uint32_t value) { bus.write16(0x0400'0138U, value); };
    const auto send = [&](std::uint32_t byte) {
        for (unsigned bit = 0; bit < 8; ++bit) {
            const auto data = (byte >> bit) & 1U;
            lines(0x74U | data);
            lines(0x76U | data);
        }
    };
    machine.set_date_time({2026, 12, 4, 21, 30, 50});
    bus.write16(0x0400'0134U, 0x8100);  // RCNT : mode général, interruption de SI
    lines(0x72);
    lines(0x76);
    send(0x46);  // écriture de l'état 2
    send(0x07);  // INT1 : chaque minute
    lines(0x72);
    machine.run_frame();
    check(machine.asleep(), "veille, IRQ 7 permise");
    const auto now = machine.hw.now;
    for (unsigned frame = 0; frame < 300; ++frame) machine.run_frame();
    const auto during = machine.hw.rtc.date_time(machine.hw.now);
    check(machine.asleep() && machine.hw.now == now && during.minute == 30 && during.second == 55,
          "300 images de veille : l'horloge a avancé de 5 secondes, pas le temps émulé");
    unsigned frames = 300;
    while (main_word(machine, wakes) == 0 && frames < 1000) {
        machine.run_frame();
        ++frames;
    }
    const auto woken = machine.hw.rtc.date_time(machine.hw.now);
    check(frames >= 598 && frames <= 600 && woken.minute == 31 && woken.second == 0 && machine.hw.now > now,
          "21:31:00, après 10 secondes de veille : l'impulsion de 7,9 ms lève l'IRQ 7, l'ARM7 se réveille");
}

// État pris en veille : version 2 ; sinon, la version 1.
void state_test() {
    const auto rom = build_test_rom("####", arm9_counting, arm7_sleep_on_lid);
    Machine awake{rom};
    const auto version = [](const std::vector<std::uint8_t>& bytes) { return (bytes[4] << 8U) | bytes[5]; };  // après « RVNS »
    check(version(awake.save_state()) == 1, "console éveillée : état de version 1");
    Machine machine{rom};
    machine.run_frame();
    const auto state = machine.save_state();
    check(version(state) == 2, "console endormie : état de version 2");
    Machine copy{rom};
    copy.load_state(state);
    check(copy.asleep(), "relu : la console dort");
    bool layouts = true;
    for (const unsigned index_bytes : {4U, 8U}) {
        Machine layout{rom};
        layout.load_state(machine.save_state(index_bytes));
        layouts = layouts && layout.asleep();
    }
    check(layouts, "version 2 dans les deux dispositions : relue");
    auto truncated = state;
    truncated.pop_back();
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(truncated); }, "version 2 sans la veille acceptée");
    auto version1 = state;
    version1[5] = 1;
    expect_failure<ravenemu::SaveStateError>([&] { Machine broken{rom}; broken.load_state(version1); }, "version 1 avec un octet de trop acceptée");
    copy.run_frame();
    machine.run_frame();
    toggle_lid(copy);
    toggle_lid(machine);
    for (unsigned frame = 0; frame < 3; ++frame) {
        copy.run_frame();
        machine.run_frame();
    }
    check(copy.save_state() == machine.save_state() && copy.frame() == machine.frame() && main_word(copy, wakes) == 1,
          "relu en veille : même réveil, même suite");
}

} // namespace

int main() {
    sleep_test();
    entry_test();
    haltcnt_test();
    custom_halt_test();
    clock_test();
    state_test();
    return 0;
}
