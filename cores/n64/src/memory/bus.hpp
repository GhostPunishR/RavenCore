#pragma once

#include "apu/audio_interface.hpp"
#include "dma/peripheral_interface.hpp"
#include "interrupts/mips_interface.hpp"
#include "memory/rdram.hpp"
#include "memory/rdram_interface.hpp"
#include "ppu/display_processor.hpp"
#include "ppu/video_interface.hpp"
#include "rsp/signal_processor.hpp"
#include "serial/serial_interface.hpp"

#include <concepts>
#include <cstdint>

// La carte des adresses physiques, vue du processeur. Seule la RDRAM connaît
// les accès de 8, 16 et 64 bits ; partout ailleurs le bus ne transporte que des
// mots de 32 bits, d'où des effets que des jeux rencontrent :
// - une écriture plus courte remplace le mot entier, par le registre décalé
//   jusqu'à la place de l'octet visé ;
// - une écriture de 64 bits n'écrit que sa moitié haute.
namespace ravenemu::n64 {

class Bus {
public:
    Bus(Rdram& rdram, RdramInterface& rdram_interface, SignalProcessor& signal, DisplayProcessor& display, MipsInterface& mips,
        VideoInterface& video, AudioInterface& audio, PeripheralInterface& peripheral, SerialInterface& serial) noexcept
        : rdram_(rdram), rdram_interface_(rdram_interface), signal_(signal), display_(display), mips_(mips), video_(video),
          audio_(audio), peripheral_(peripheral), serial_(serial) {}

    [[nodiscard]] Rdram& rdram() noexcept { return rdram_; }

    // `address` est aligné sur la taille de T.
    template <std::unsigned_integral T>
    [[nodiscard]] T read(std::uint32_t address) noexcept {
        if (address < rdram_end) return rdram_.read<T>(address);
        if constexpr (sizeof(T) == 8) {
            const auto high = read_word(address);
            return (static_cast<T>(high) << 32U) | read_word(address + 4U);
        } else {
            const auto shift = (4U - sizeof(T) - (address & 3U)) * 8U;
            return static_cast<T>(read_word(address) >> shift);
        }
    }

    // `value` est le registre entier : sur le bus, ses octets voisins comptent.
    template <std::unsigned_integral T>
    void write(std::uint32_t address, std::uint64_t value) noexcept {
        if (address < rdram_end) {
            rdram_.write<T>(address, static_cast<T>(value));
        } else if constexpr (sizeof(T) == 8) {
            write_word(address, static_cast<std::uint32_t>(value >> 32U));
        } else {
            const auto shift = (4U - sizeof(T) - (address & 3U)) * 8U;
            write_word(address & ~3U, static_cast<std::uint32_t>(value) << shift);
        }
    }

private:
    static constexpr std::uint32_t rdram_end = 0x03F00000;

    // La cartouche tient compte de l'adresse exacte, les autres du mot.
    [[nodiscard]] std::uint32_t read_word(std::uint32_t address) noexcept;
    void write_word(std::uint32_t address, std::uint32_t value) noexcept;

    Rdram& rdram_;
    RdramInterface& rdram_interface_;
    SignalProcessor& signal_;
    DisplayProcessor& display_;
    MipsInterface& mips_;
    VideoInterface& video_;
    AudioInterface& audio_;
    PeripheralInterface& peripheral_;
    SerialInterface& serial_;
};

} // namespace ravenemu::n64
