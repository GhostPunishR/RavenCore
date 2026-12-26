#include "machine/machine.hpp"

#include <utility>

namespace ravenemu::n64 {

Machine::Machine(std::vector<std::uint8_t> image, MachineOptions options)
    : rom_(std::move(image)), rdram_(options.expansion_pak ? Rdram::expanded_size : Rdram::standard_size), mips_(pins_),
      signal_(rdram_, mips_, scheduler_), display_(rdram_, signal_.memory(), mips_, scheduler_), signal_program_(signal_, display_),
      video_(rom_.header().tv, rdram_, mips_, scheduler_), audio_(video_.clock(), rdram_, mips_, scheduler_),
      peripheral_(rom_, rdram_, mips_, scheduler_), serial_(rdram_, peripheral_chip_, mips_, scheduler_),
      bus_(rdram_, rdram_interface_, signal_, display_, mips_, video_, audio_, peripheral_, serial_), cpu_(bus_, pins_, scheduler_) {
    peripheral_chip_.controllers[0].connected = true;
    boot();
}

void Machine::run_field() {
    field_finished_ = false;
    while (!field_finished_) {
        cpu_.run();
        scheduler_.dispatch([this](Event event) { handle(event); });
    }
}

void Machine::handle(Event event) {
    switch (event) {
    case Event::signal_processor: run_signal_program(); break;
    case Event::display_processor: display_.advance(); break;
    case Event::timer: cpu_.system().reach_compare(); break;
    case Event::video_interrupt: video_.reach_interrupt_line(); break;
    case Event::video_field:
        if (video_.advance()) field_finished_ = true;
        break;
    case Event::cartridge_dma: peripheral_.finish_dma(); break;
    case Event::cartridge_write: peripheral_.finish_write(); break;
    case Event::serial_dma: serial_.finish_dma(); break;
    case Event::audio_buffer: audio_.finish_buffer(); break;
    case Event::count: break;
    }
}

// Le RSP avance à côté du processeur par tranches courtes, une instruction par
// cycle : chacun voit les écritures de l'autre avec au plus une tranche de retard.
void Machine::run_signal_program() noexcept {
    constexpr std::uint32_t slice = 128;
    signal_program_.run(slice);
    if (signal_.running()) scheduler_.after(Event::signal_processor, rcp_cycles(slice));
}

} // namespace ravenemu::n64
