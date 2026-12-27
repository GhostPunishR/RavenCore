#pragma once

#include "apu/audio_output.hpp"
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
        : video_clock_(video_clock), rdram_(rdram), interrupts_(interrupts), scheduler_(scheduler), output_(video_clock) {}

    [[nodiscard]] std::uint32_t read(std::uint32_t address) const noexcept;
    void write(std::uint32_t address, std::uint32_t value) noexcept;

    void finish_buffer();

    // Le son joué depuis le dernier appel, à la cadence d'AudioOutput : gauche,
    // droite, gauche…
    [[nodiscard]] std::vector<std::int16_t> take_samples();

    template <class Archive>
    void serialize(Archive& archive) {
        for (auto& buffer : buffers_) {
            archive(buffer.address, buffer.length);
            archive.require(buffer.length <= length_mask);
        }
        archive(queued_, address_, rate_divider_, bit_rate_, enabled_, buffer_end_, buffer_duration_, output_);
        archive.require(queued_ <= buffers_.size() && rate_divider_ < AudioOutput::maximum_period && buffer_duration_ != 0);
        archive.require(scheduler_.date(Event::audio_buffer) == (queued_ != 0 ? buffer_end_ : Scheduler::never) && buffer_end_ <= Scheduler::latest);
    }

private:
    struct Buffer {
        std::uint32_t address = 0;
        std::uint32_t length = 0;
    };

    void queue(std::uint32_t length);
    void play(Cycles start);
    [[nodiscard]] std::uint32_t remaining() const noexcept;

    static constexpr std::uint32_t length_mask = 0x0003FFF8;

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
    AudioOutput output_;
};

} // namespace ravenemu::n64
