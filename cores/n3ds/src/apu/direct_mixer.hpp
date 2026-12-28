#pragma once

#include "apu/capture_unit.hpp"
#include "apu/direct_channel.hpp"
#include "apu/sample_queue.hpp"
#include "memory/physical_memory.hpp"

#include <array>
#include <span>

// Les canaux directs, leur mélange et leurs captures. Leur son s'ajoute à celui du
// processeur sonore.
namespace ravenemu::n3ds {

class DirectMixer {
public:
    explicit DirectMixer(PhysicalMemory& memory) noexcept : memory_(memory) {}

    void reset() noexcept;
    void mix_into(std::span<StereoSample> frame) noexcept;

    std::array<DirectChannel, 32> channels;
    std::array<CaptureUnit, 2> captures;

    template <class Archive>
    void serialize(Archive& archive) { archive(channels, captures); }

private:
    PhysicalMemory& memory_;
};

} // namespace ravenemu::n3ds
