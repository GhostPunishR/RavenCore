#pragma once

#include "memory/physical_memory.hpp"

#include <cstdint>

// Une des deux captures : elle range en mémoire le mélange des canaux directs (GBATEK,
// « CSND Capture Registers »).
namespace ravenemu::n3ds {

class CaptureUnit {
public:
    // Les réglages peuvent changer pendant la capture.
    bool repeats{true};
    bool eight_bits{};
    std::uint32_t address{};  // physique
    std::uint32_t size{};     // en octets

    void set_period(std::uint32_t period) noexcept;
    void start() noexcept;
    void stop() noexcept { active_ = false; }
    [[nodiscard]] bool active() const noexcept { return active_; }

    // Le mélange pendant un échantillon rendu.
    void record(PhysicalMemory& memory, std::int16_t sample) noexcept;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(repeats, eight_bits, address, size, period_, ticks_, position_, active_);
        archive.require(period_ >= shortest_period);
    }

private:
    static constexpr std::uint32_t shortest_period = 0x42;

    std::uint32_t period_{shortest_period};
    std::uint32_t ticks_{};
    std::uint32_t position_{};
    bool active_{};
};

} // namespace ravenemu::n3ds
