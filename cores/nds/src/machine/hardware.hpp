#pragma once

#include "cartridge/game_card.hpp"
#include "cpu/cp15.hpp"
#include "dma/dma_channel.hpp"
#include "ppu/engine2d.hpp"
#include "ppu/geometry/geometry_engine.hpp"
#include "ppu/line_thread.hpp"
#include "ppu/raster/render_registers.hpp"
#include "ppu/raster/renderer.hpp"
#include "ppu/raster/render_thread.hpp"
#include "ppu/display_capture.hpp"
#include "input/keypad.hpp"
#include "ppu/main_memory_display.hpp"
#include "ppu/vram.hpp"
#include "ppu/lcd_timing.hpp"
#include "interrupts/interrupt_controller.hpp"
#include "ipc/ipc.hpp"
#include "machine/drawn_lines.hpp"
#include "machine/scheduler.hpp"
#include "math/divider.hpp"
#include "math/square_root.hpp"
#include "memory/memory.hpp"
#include "rtc/real_time_clock.hpp"
#include "rtc/rtc_interrupt.hpp"
#include "apu/sound.hpp"
#include "spi/spi_bus.hpp"
#include "timers/timers.hpp"
#include "wifi/wifi.hpp"

#include <array>
#include <cstdint>
#include <vector>

// Le matériel du DS hors processeurs : ce que les deux bus partagent.
namespace ravenemu::nds {

struct Hardware {
    // État instantané (ravenemu/state_archive.hpp).
    template <class Archive>
    void serialize(Archive& archive) {
        archive(scheduler, irq9, irq7, ipc, divider, square_root, timers9, timers7, lcd, cp15, memory, card, spi, rtc, rtc_interrupt,
                sound, keys, extended_keys, key_control, external_memory, post_boot, power_control9, power_control7, dma9, dma7, dma_fill,
                vram, engine_a, engine_b, main_memory_display, display_capture, geometry, render_registers, renderer, frame, now,
                arm9_cycles, arm7_cycles, arm9_halted, arm7_halted);
    }
    Scheduler scheduler;
    InterruptController irq9{irq::arm9_bits};
    InterruptController irq7{irq::arm7_bits};
    Ipc ipc{irq9, irq7};
    Divider divider;
    SquareRoot square_root;
    Timers timers9{irq9};
    Timers timers7{irq7};
    LcdTiming lcd{irq9, irq7};
    Cp15 cp15;
    Memory memory;
    GameCard card;
    SpiBus spi;
    RealTimeClock rtc;
    RtcInterrupt rtc_interrupt;  // /INT, RCNT et IRQ 7
    Sound sound;
    // Contrôleur Wi-Fi (0x04800000). Hors de `serialize` : la machine ne
    // l'écrit que dans la version 3 de l'état (machine_state.cpp).
    Wifi wifi{irq7};

    // KEYINPUT (bits 0-9, 0 = appuyé) ; EXTKEYIN de l'ARM7 : X, Y, crayon
    // posé (bit 6) et couvercle fermé (bit 7), les bits 2, 4 et 5 levés.
    std::uint32_t keys{0x03ffU};
    std::uint32_t extended_keys{0x007fU};
    std::array<std::uint32_t, 2> key_control{};
    // EXMEMCNT : bits 0-6 propres à chaque CPU, bits 7-15 écrits par l'ARM9.
    std::array<std::uint32_t, 2> external_memory{};
    std::array<std::uint32_t, 2> post_boot{};
    std::uint32_t power_control9{};  // POWCNT1
    std::uint32_t power_control7{1}; // POWCNT2 : haut-parleurs
    std::array<DmaChannel, 4> dma9{};
    std::array<DmaChannel, 4> dma7{};
    std::array<std::uint32_t, 4> dma_fill{};  // DMA0FILL à DMA3FILL (ARM9)
    Vram vram;
    Engine2d engine_a{true};
    Engine2d engine_b{false};
    MainMemoryDisplay main_memory_display;  // DISP_MMEM_FIFO, mode 3 du moteur A
    DisplayCapture display_capture;         // DISPCAPCNT
    geometry::GeometryEngine geometry;
    RenderRegisters render_registers;  // 0x04000320 à 0x040003BF
    Renderer renderer;
    // Après le rendu et ce qu'il lit, pour être détruit avant eux ; hors état.
    RenderThread render_thread{renderer};

    // Après un changement du moteur de géométrie : IRQ 21 (un niveau, que
    // l'acquittement n'efface pas) et prochain rendez-vous.
    // KEYINPUT ou KEYCNT changés : IRQ 12 des CPU vérifiés (bit 0 : ARM9, bit
    // 1 : ARM7) dont la condition est vraie.
    void keypad_changed(unsigned cpus) noexcept {
        if ((cpus & 1U) != 0 && keypad_interrupt(keys, key_control[0])) irq9.request(irq::keypad);
        if ((cpus & 2U) != 0 && keypad_interrupt(keys, key_control[1])) irq7.request(irq::keypad);
    }
    void request_geometry_irq() noexcept {
        if (geometry.irq_condition()) irq9.request(irq::geometry_fifo);
    }
    void geometry_changed() noexcept {
        request_geometry_irq();
        auto next = geometry.next_event();
        // Moteur au repos, FIFO à moins de la moitié, et une DMA de géométrie
        // que feed_geometry (bus9.hpp) a laissée en route après ses huit envois
        // de 112 mots : aucune commande en cours ne la relancerait. Elle
        // reprend un cycle après le temps du moteur.
        if (next == Scheduler::never && geometry.wants_dma() && geometry_dma_waiting()) next = geometry.time() + 1;
        if (next == Scheduler::never) scheduler.cancel(Event::geometry);
        else scheduler.schedule(Event::geometry, next);
    }
    // Un canal de l'ARM9 actif, au départ par le FIFO de géométrie (mode 7).
    [[nodiscard]] bool geometry_dma_waiting() const noexcept {
        for (unsigned index = 0; index < 4; ++index)
            if (dma9[index].enabled() && dma_timing(dma9[index].control, true, index) == DmaTiming::geometry_fifo) return true;
        return false;
    }
    // Les deux écrans en ARGB8888, 256 × 192 chacun : celui du haut, puis
    // celui du bas. POWCNT1 bit 15 met le moteur A en haut.
    static constexpr std::size_t screen_pixels = 256 * 192;
    std::vector<std::uint32_t> frame = std::vector<std::uint32_t>(2 * screen_pixels, 0xff00'0000U);
    DrawnLines drawn_a;  // lignes de `frame` dessinées par chaque moteur ; hors état
    DrawnLines drawn_b;
    // Après tout ce que ses lignes lisent et écrivent, pour être détruit avant ; hors état.
    LineThread line_thread{vram, memory, renderer, render_thread};

    // Temps : `now` en cycles système ; chaque CPU compte les siens et
    // avance jusqu'à la fin de la tranche en cours.
    Cycles now{};
    Cycles arm9_cycles{};
    Cycles arm7_cycles{};
    bool arm9_halted{};
    bool arm7_halted{};
    // Où s'arrête la tranche en cours de chaque CPU ; à 0, elle s'interrompt
    // après l'instruction en cours (Halt, CP15, ligne d'IRQ). Hors état.
    Cycles arm9_limit{};
    Cycles arm7_limit{};
    // WRAMCNT écrit par l'ARM9 : la carte de l'ARM7 a changé. Hors état.
    bool wram_moved{};
    void halt_arm9() noexcept {
        arm9_halted = true;
        arm9_limit = 0;
    }
    void halt_arm7() noexcept {
        arm7_halted = true;
        arm7_limit = 0;
    }
    // Veille (HALTCNT mode 3) : toute la machine s'arrête jusqu'à ce que IE
    // ET IF de l'ARM7 ne soit plus nul. Hors de `serialize` : la machine ne
    // l'écrit que dans les versions 2 et 3 de l'état (machine_state.cpp).
    bool asleep{};

    // HALTCNT (0x04000301, ARM7), bits 6-7 : 2 = Halt, 3 = veille ; 0 ne fait
    // rien, et 1 (mode GBA) n'est pas modélisé.
    void power_down(std::uint32_t haltcnt) noexcept {
        const auto mode = (haltcnt >> 6U) & 3U;
        if (mode >= 2) halt_arm7();
        if (mode == 3) asleep = true;
    }

    [[nodiscard]] Cycles arm9_time() const noexcept { return arm9_cycles >> 1U; }
    [[nodiscard]] Cycles arm7_time() const noexcept { return arm7_cycles; }
    // Slot GBA attribué à l'ARM7 (EXMEMCNT bit 7 de l'ARM9).
    [[nodiscard]] bool gba_slot_arm7() const noexcept { return (external_memory[0] & 0x80U) != 0; }
    // Slot de la cartouche DS attribué à l'ARM7 (EXMEMCNT bit 11 de l'ARM9).
    [[nodiscard]] bool card_arm7() const noexcept { return (external_memory[0] & 0x800U) != 0; }
    // POWCNT2 bit 1 : les ports de la Wi-Fi et WIFIWAITCNT ; coupés, ils se
    // lisent à 0 et ignorent les écritures.
    [[nodiscard]] bool wifi_powered() const noexcept { return (power_control7 & 2U) != 0; }
};

} // namespace ravenemu::nds
