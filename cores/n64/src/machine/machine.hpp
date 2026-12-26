#pragma once

#include "apu/audio_interface.hpp"
#include "cartridge/rom.hpp"
#include "cpu/cpu.hpp"
#include "dma/peripheral_interface.hpp"
#include "input/controller.hpp"
#include "interrupts/interrupt_pins.hpp"
#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/bus.hpp"
#include "memory/rdram.hpp"
#include "memory/rdram_interface.hpp"
#include "ppu/display_processor.hpp"
#include "ppu/video_interface.hpp"
#include "rsp/scalar_unit.hpp"
#include "rsp/signal_processor.hpp"
#include "serial/peripheral_chip.hpp"
#include "serial/serial_interface.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// Une Nintendo 64 complète, sa cartouche en place.
namespace ravenemu::n64 {

struct MachineOptions {
    bool expansion_pak = true;
};

class Machine {
public:
    // Lève RomLoadError si `image` n'est pas une cartouche N64.
    explicit Machine(std::vector<std::uint8_t> image, MachineOptions options = {});
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // Exécute une trame de l'image, un soixantième de seconde en NTSC.
    void run_field();

    void set_controller(std::size_t port, const ControllerState& state) noexcept { peripheral_chip_.controllers.at(port) = state; }

    [[nodiscard]] const Rom& rom() const noexcept { return rom_; }
    [[nodiscard]] const VideoFrame& frame() const noexcept { return video_.frame(); }
    [[nodiscard]] double field_rate() const noexcept { return video_.field_rate(); }
    [[nodiscard]] std::uint32_t sample_rate() const noexcept { return audio_.sample_rate(); }
    [[nodiscard]] std::vector<std::int16_t> take_samples() { return audio_.take_samples(); }

    [[nodiscard]] Cpu& cpu() noexcept { return cpu_; }
    [[nodiscard]] Bus& bus() noexcept { return bus_; }
    [[nodiscard]] Rdram& rdram() noexcept { return rdram_; }
    [[nodiscard]] SignalProcessor& signal_processor() noexcept { return signal_; }
    [[nodiscard]] ScalarUnit& signal_program() noexcept { return signal_program_; }

private:
    void boot() noexcept;
    void handle(Event event);
    void run_signal_program() noexcept;

    Rom rom_;
    Scheduler scheduler_;
    InterruptPins pins_;
    Rdram rdram_;
    RdramInterface rdram_interface_;
    MipsInterface mips_;
    SignalProcessor signal_;
    DisplayProcessor display_;
    ScalarUnit signal_program_;
    VideoInterface video_;
    AudioInterface audio_;
    PeripheralInterface peripheral_;
    PeripheralChip peripheral_chip_;
    SerialInterface serial_;
    Bus bus_;
    Cpu cpu_;
    bool field_finished_ = false;
};

} // namespace ravenemu::n64
