#include "machine/machine.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace ravenemu::nds {

Machine::Machine(std::vector<std::uint8_t> rom) : Machine(std::make_shared<const std::vector<std::uint8_t>>(std::move(rom))) {}

Machine::Machine(SharedRom rom, const UserSettings& settings) : header(parse_header(*rom)) {
    hw.irq9.interrupt_slice(hw.arm9_limit);
    hw.irq7.interrupt_slice(hw.arm7_limit);
    hw.card.insert(std::move(rom), cartridge_chip_id(header));
    bus9.swi = {[](void* bios, std::uint32_t comment, bool thumb) {
                    return static_cast<Bios<Arm9, Bus9, true>*>(bios)->call(comment, thumb);
                },
                &bios9};
    bus7.swi = {[](void* bios, std::uint32_t comment, bool thumb) {
                    return static_cast<Bios<Arm7, Bus7, false>*>(bios)->call(comment, thumb);
                },
                &bios7};
    bus9.instruction = {[](const void* cpu) { return static_cast<const Arm9*>(cpu)->instruction_address(); }, &arm9};
    bus7.instruction = {[](const void* cpu) { return static_cast<const Arm7*>(cpu)->instruction_address(); }, &arm7};
    // Les canaux du son lisent leurs échantillons, et les captures écrivent
    // les leurs, par le bus de l'ARM7.
    hw.sound.set_source({[](void* bus, std::uint32_t address, unsigned width) { return static_cast<Bus7*>(bus)->peek(address, width); },
                         &bus7});
    hw.sound.set_sink({[](void* bus, std::uint32_t address, std::uint32_t value, unsigned width) {
                           static_cast<Bus7*>(bus)->poke(address, value, width);
                       },
                       &bus7});
    hw.spi.set_user_settings(settings);
    direct_boot(settings);
    hw.lcd.start(hw.scheduler, hw.now);
}

void Machine::take_memory_of(Machine& previous) noexcept {
    auto& ram = hw.memory.main_ram;
    std::copy(ram.begin(), ram.end(), previous.hw.memory.main_ram.begin());
    ram.swap(previous.hw.memory.main_ram);
    hw.cp15.take_dtcm_of(previous.hw.cp15);
    bus9.close_code();
    bus7.close_code();
}

void Machine::run_until(Cycles target) {
    while (hw.now < target && !sleeping()) {
        // Les deux CPU arrêtés : rien ne change avant le prochain événement.
        const auto idle = hw.arm9_halted && !hw.irq9.line() && hw.arm7_halted && !hw.irq7.pending();
        const auto end = std::min({target, hw.scheduler.next(), idle ? target : hw.now + max_slice});
        run_arm9(end);
        run_arm7(end);
        hw.now = end;
        settle(end);
    }
    // L'état instantané attend des timers à l'heure.
    hw.timers9.advance(hw.now);
    hw.timers7.advance(hw.now);
}

// Pour l'hôte, une image dure LcdTiming::frame_cycles : la console qui
// s'endort passe le reste de l'image en veille.
void Machine::run_frame() {
    const auto start = hw.now;
    const auto frame = hw.lcd.frames();
    while (hw.lcd.frames() == frame) {
        if (sleeping()) {
            sleep_for(LcdTiming::frame_cycles - std::min(hw.now - start, LcdTiming::frame_cycles));
            return;
        }
        run_for(LcdTiming::line_cycles);
    }
}

// Veille : rien n'avance, sauf l'horloge temps réel, dont l'interruption
// peut réveiller l'ARM7 ; le son se tait. L'horloge passe par chacun de ses
// changements : une impulsion plus courte qu'une image lève aussi l'IRQ 7.
void Machine::sleep_for(Cycles duration) {
    hw.sound.silence(duration);
    while (duration > 0) {
        const auto next = hw.rtc.next_change(hw.now);
        const auto step = next == Scheduler::never ? duration : std::min(duration, next - hw.now);
        hw.rtc.pass(step, hw.now);
        hw.rtc_interrupt.check(hw.rtc, hw.scheduler, hw.irq7, hw.now);
        duration -= step;
    }
}

void Machine::set_touch(bool pressed, unsigned x, unsigned y) noexcept {
    hw.spi.touch_screen().set_touch(pressed, x, y);
    hw.extended_keys = pressed ? hw.extended_keys & ~0x40U : hw.extended_keys | 0x40U;
}

void Machine::set_button(Button button, bool pressed) noexcept {
    const auto bit = button_bit(button);
    auto& bits = bit < 16 ? hw.keys : hw.extended_keys;
    const auto mask = 1U << (bit & 15U);
    const auto before = bits;
    bits = pressed ? bits & ~mask : bits | mask;
    if (bit < 16 && bits != before) hw.keypad_changed(3);  // KEYCNT ne voit que KEYINPUT
}

void Machine::set_lid_closed(bool closed) noexcept {
    const auto was_closed = (hw.extended_keys & 0x80U) != 0;
    hw.extended_keys = closed ? hw.extended_keys | 0x80U : hw.extended_keys & ~0x80U;
    if (was_closed && !closed) hw.irq7.request(irq::hinge);
}

// L'ARM9 ne sort de Halt que si IME le permet (GBATEK, « BIOS Halt Functions »).
void Machine::run_arm9(Cycles end) {
    const auto limit = end * 2;
    while (hw.arm9_cycles < limit) {
        if (hw.arm9_halted) {
            if (!hw.irq9.line()) {
                hw.arm9_cycles = limit;
                return;
            }
            hw.arm9_halted = false;
        }
        hw.arm9_limit = limit;
        arm9.run(hw.irq9.line(), [this] { return hw.arm9_cycles < hw.arm9_limit; });
        if (bus9.cp15_changed) sync_cp15();
    }
}

// L'ARM7 sort de Halt, et de la veille, dès que IE ET IF n'est plus nul,
// quel que soit IME.
void Machine::run_arm7(Cycles end) {
    if (std::exchange(hw.wram_moved, false)) bus7.close_code();
    while (hw.arm7_cycles < end) {
        if (hw.arm7_halted) {
            if (!hw.irq7.pending()) {
                hw.arm7_cycles = end;
                return;
            }
            hw.arm7_halted = false;
            hw.asleep = false;
        }
        hw.arm7_limit = end;
        arm7.run(hw.irq7.line(), [this] { return hw.arm7_cycles < hw.arm7_limit; });
    }
}

void Machine::settle(Cycles now) {
    if (hw.timers9.due(now)) hw.timers9.advance(now);
    if (hw.timers7.due(now)) hw.timers7.advance(now);
    hw.sound.run(now);
    while (const auto event = hw.scheduler.take_due(now)) {
        if (*event == Event::lcd) on_lcd_event(hw.lcd.on_event(hw.scheduler, now), now);
        else if (*event == Event::card) on_card_event();
        else if (*event == Event::spi) hw.spi.on_event(hw.irq7);
        else if (*event == Event::rtc) hw.rtc_interrupt.check(hw.rtc, hw.scheduler, hw.irq7, now);
        else if (*event == Event::geometry) {
            hw.geometry.run(now);
            bus9.feed_geometry();
        }
    }
    if (hw.timers9.due(now)) hw.scheduler.schedule(Event::timers9, hw.timers9.plan_overflow());
    if (hw.timers7.due(now)) hw.scheduler.schedule(Event::timers7, hw.timers7.plan_overflow());
}

// Débuts de ligne : rendu et DMA de V-Blank ; H-Blank : DMA de H-Blank de
// l'ARM9, sur les lignes visibles seulement (GBATEK).
void Machine::on_lcd_event(LcdTiming::Phase phase, Cycles now) {
    const auto line = hw.lcd.line();
    switch (phase) {
    case LcdTiming::Phase::line_start:
        if (line == 0) {
            arm_main_memory_display();
            hw.display_capture.start_frame();
        }
        if (line < LcdTiming::visible_lines) render_line(line);
        // Le rendu 3D commence à la ligne 214 (GBATEK, RDLINES_COUNT), pour
        // l'image suivante : la RAM de rendu, échangée au V-Blank.
        if (line == render_3d_line)
            hw.render_thread.start(hw.geometry.polygons().rendering(), hw.engine_a.read(0x60) & 0xffffU, hw.render_registers, hw.vram);
        if (line == LcdTiming::visible_lines) {
            hw.display_capture.end_frame();
            bus9.trigger_dma(DmaTiming::vblank);
            bus7.trigger_dma(DmaTiming::vblank);
            hw.line_thread.finish();    // l'image est entière
            hw.render_thread.finish();  // avant de remplacer la RAM de rendu
            hw.geometry.on_vblank(now);  // SWAP_BUFFERS libéré
            hw.geometry_changed();
        }
        break;
    case LcdTiming::Phase::hblank9:
        if (line < LcdTiming::visible_lines) bus9.trigger_dma(DmaTiming::hblank);
        break;
    case LcdTiming::Phase::hblank7: break;
    }
}

// Un mot de la cartouche est prêt : DMA « cartouche » du CPU qui a le slot.
void Machine::on_card_event() {
    const auto arm7 = hw.card_arm7();
    if (!hw.card.on_event(arm7 ? hw.irq7 : hw.irq9)) return;
    if (arm7) bus7.trigger_dma(DmaTiming::cartridge);
    else bus9.trigger_dma(DmaTiming::cartridge);
}

// Ligne 0 : les DMA de l'ARM9 actives en mode 4 alimenteront la FIFO
// d'affichage pendant cette image.
void Machine::arm_main_memory_display() noexcept {
    for (unsigned index = 0; index < 4; ++index) {
        const auto& channel = hw.dma9[index];
        if (channel.enabled() && dma_timing(channel.control, true, index) == DmaTiming::main_memory_display)
            hw.main_memory_display.arm(index);
    }
}

// Mode 3 du moteur A : les rafales de DMA remplissent la FIFO jusqu'à une
// ligne entière (32 rafales de 4 mots), ou jusqu'à ce qu'aucun canal ne
// l'alimente plus.
void Machine::feed_main_memory_display() {
    auto& display = hw.main_memory_display;
    for (unsigned burst = 0; burst < 64 && display.size() < MainMemoryDisplay::line_words; ++burst) {
        auto fed = false;
        for (unsigned index = 0; index < 4; ++index) {
            auto& channel = hw.dma9[index];
            if (!display.armed(index) || !channel.enabled() ||
                dma_timing(channel.control, true, index) != DmaTiming::main_memory_display)
                continue;
            run_dma(bus9, channel, index, true, hw.irq9);
            fed = true;
        }
        if (!fed) return;
    }
}

// Chaque moteur dessine la ligne au début de celle-ci ; POWCNT1 bit 15 place
// le moteur A sur l'écran du haut. Une ligne inchangée est encore à l'écran ;
// les autres vont au fil des lignes (line_thread.hpp).
void Machine::render_line(unsigned line) {
    const auto a_on_top = (hw.power_control9 & 0x8000U) != 0;
    const auto screen_line = [&](bool top) {
        const auto start = line * Engine2d::width + (top ? 0U : Hardware::screen_pixels);
        return LineThread::Pixels{&hw.frame[start], Engine2d::width};
    };
    auto& a = hw.engine_a;
    a.start_line(line);
    // Ce qu'une capture ou un autre mode d'affichage lit ou écrit n'attend pas.
    if (((a.display_control() >> 16U) & 3U) >= 2 || hw.display_capture.active()) {
        hw.drawn_a.forget(line);
        render_captured_line(line, screen_line(a_on_top));
    } else {
        const auto image = a.shows_three_d() ? hw.render_thread.image() : 0U;
        if (!hw.drawn_a.holds(line, {a.line_source(), hw.vram.screen_revision(true) + hw.memory.screen_revision + image, a_on_top}))
            hw.line_thread.push(true, line, hw.drawn_a.engine(line), screen_line(a_on_top));
    }
    a.advance_references();
    auto& b = hw.engine_b;
    b.start_line(line);
    if (!hw.drawn_b.holds(line, {b.line_source(), hw.vram.screen_revision(false) + hw.memory.screen_revision, !a_on_top}))
        hw.line_thread.push(false, line, hw.drawn_b.engine(line), screen_line(!a_on_top));
    b.advance_references();
}

// Ligne du moteur A dessinée sur-le-champ : la capture en écrit l'image dans
// la VRAM, et les modes 2 et 3 montrent la VRAM ou la FIFO.
void Machine::render_captured_line(unsigned line, std::span<std::uint32_t, Engine2d::width> out) {
    auto& engine = hw.engine_a;
    std::array<std::uint16_t, Engine2d::width> colors;
    std::array<std::uint16_t, Engine2d::width> layer3d;
    std::array<std::uint8_t, Engine2d::width> alpha3d;
    hw.render_thread.wait_line(line);
    hw.renderer.line(line, layer3d, alpha3d);
    engine.compose_line(line, hw.vram, hw.memory, colors, layer3d.data(), alpha3d.data());
    // La FIFO de la RAM principale sert à l'affichage (mode 3) et à la capture.
    const auto fifo_display = ((engine.display_control() >> 16U) & 3U) == 3;
    std::array<std::uint16_t, Engine2d::width> fifo{};
    if (fifo_display || hw.display_capture.reads_fifo(line)) {
        feed_main_memory_display();
        fifo = hw.main_memory_display.take_line();
    }
    if (fifo_display) colors = fifo;
    hw.display_capture.capture_line(line, engine.graphics_line(), layer3d, fifo, hw.vram, engine.display_control());
    to_argb(colors, engine.master_brightness(), out);
}

void Machine::sync_cp15() noexcept {
    bus9.cp15_changed = false;
    arm9.vector_base = hw.cp15.vector_base();
    arm9.load_interworking = hw.cp15.load_interworking();
}

} // namespace ravenemu::nds
