#pragma once

#include "interrupts/mips_interface.hpp"
#include "machine/scheduler.hpp"
#include "memory/rdram.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// AI (0x04500000) : joue des tampons de son 16 bits stéréo pris en mémoire. Il
// en tient deux, celui qu'il joue et le suivant ; l'interruption annonce qu'une
// place se libère.
namespace ravenemu::n64 {

class AudioInterface {
public:
    AudioInterface(std::uint32_t video_clock, const Rdram& rdram, MipsInterface& interrupts, Scheduler& scheduler) noexcept
        : video_clock_(video_clock), rdram_(rdram), interrupts_(interrupts), scheduler_(scheduler) {}

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    void finish_buffer();

    // Échantillons par seconde du tampon en cours.
    [[nodiscard]] std::uint32_t sample_rate() const noexcept { return video_clock_ / (rate_divider_ + 1U); }
    // Échantillons joués depuis le dernier appel : gauche, droite, gauche…
    [[nodiscard]] std::vector<std::int16_t> take_samples();

private:
    struct Buffer {
        std::uint32_t address = 0;
        std::uint32_t length = 0;
    };

    void queue(std::uint32_t length);
    void play();
    [[nodiscard]] std::uint32_t remaining() const noexcept;

    // Un hôte qui ne relève pas le son n'en garde que deux secondes environ.
    static constexpr std::size_t maximum_samples = 200'000;

    std::uint32_t video_clock_;
    const Rdram& rdram_;
    MipsInterface& interrupts_;
    Scheduler& scheduler_;
    std::array<Buffer, 2> buffers_{};
    std::uint32_t queued_ = 0;
    std::uint32_t address_ = 0;
    std::uint32_t rate_divider_ = 0x3FFF;
    std::uint32_t bit_rate_ = 0;
    bool enabled_ = false;
    Cycles buffer_end_ = 0;
    Cycles buffer_duration_ = 1;
    std::vector<std::int16_t> samples_;
};

} // namespace ravenemu::n64
