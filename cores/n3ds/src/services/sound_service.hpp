#pragma once

#include "apu/sound_processor.hpp"
#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// « dsp::DSP » : le programme y charge le microprogramme du processeur sonore, le
// démarre par un tube et y trouve la mémoire qu'ils partagent. Le microprogramme
// est accepté sans être lu : SoundProcessor fait son travail.
namespace ravenemu::n3ds {

class SoundService final : public Service {
public:
    SoundService(Kernel& kernel, SoundProcessor& processor) : kernel_(kernel), processor_(processor) {}
    void handle(Request& request) override;
    // Fin d'une trame : le programme peut préparer la suivante.
    void frame_done();

    template <class Archive>
    void serialize(Archive& archive) {
        for (auto& kind : events_)
            for (auto& event : kind) archive.optional_object(event);
        archive.object(semaphore_);
        archive.dynamic(answer_, largest_answer);
        archive(stopped_);
    }

private:
    static constexpr std::uint32_t interrupt_kinds = 3;
    static constexpr std::uint32_t channels = 8;
    static constexpr std::uint32_t pipe_interrupt = 2;
    static constexpr std::uint32_t sound_channel = 2;
    static constexpr std::size_t largest_answer = 0x100;

    [[nodiscard]] bool handle_registers(Request& request);
    void register_event(Request& request);
    void read_pipe(Request& request);
    void write_pipe(Request& request);
    void run_command(std::uint32_t command);

    Kernel& kernel_;
    SoundProcessor& processor_;
    std::array<std::array<std::shared_ptr<Event>, channels>, interrupt_kinds> events_;
    std::shared_ptr<Event> semaphore_ = std::make_shared<Event>(Reset::one_shot);
    std::vector<std::uint8_t> answer_;  // du processeur sonore, dans le tube du son
    bool stopped_{};                    // l'arrêt demandé est fait : annoncé dans le registre n° 0
};

} // namespace ravenemu::n3ds
