#pragma once

#include "apu/direct_mixer.hpp"
#include "kernel/kernel.hpp"
#include "services/service.hpp"

#include <array>
#include <cstdint>
#include <memory>

// « csnd:SND », le premier service sonore de la console : le programme écrit des
// commandes dans une mémoire partagée, puis les fait exécuter d'un coup.
namespace ravenemu::n3ds {

class DirectSoundService final : public Service {
public:
    DirectSoundService(Kernel& kernel, DirectMixer& mixer) : kernel_(kernel), mixer_(mixer) {}
    void handle(Request& request) override;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.object(memory_);
        archive.object(mutex_);
        archive(size_, channel_state_, capture_state_, taken_captures_);
        archive.require(size_ <= memory_->pages.size() * std::uint64_t{page_size});
    }

private:
    using Parameters = std::array<std::uint32_t, 6>;

    void initialize(Request& request);
    [[nodiscard]] bool execute(std::uint32_t offset);
    void run(std::uint32_t command, const Parameters& parameters);
    void run_channel(std::uint32_t command, const Parameters& parameters);
    void run_capture(std::uint32_t command, const Parameters& parameters);
    // État des canaux et des captures, dans la mémoire partagée.
    void write_state();

    [[nodiscard]] std::uint32_t read(std::uint32_t offset);
    void write(std::uint32_t offset, std::uint32_t value);

    Kernel& kernel_;
    DirectMixer& mixer_;
    std::shared_ptr<MemoryBlock> memory_ = std::make_shared<MemoryBlock>();
    std::shared_ptr<Mutex> mutex_ = std::make_shared<Mutex>();
    std::uint32_t size_{};
    std::uint32_t channel_state_{}, capture_state_{};  // places dans la mémoire partagée
    std::uint32_t taken_captures_{};
};

} // namespace ravenemu::n3ds
