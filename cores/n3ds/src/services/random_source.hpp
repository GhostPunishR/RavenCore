#pragma once

#include "services/request.hpp"

#include <array>
#include <cstdint>
#include <span>

// Octets au hasard donnés au programme. La suite est la même à chaque partie,
// pour qu'elle puisse être rejouée : elle ne protège aucun secret.
namespace ravenemu::n3ds {

class RandomSource {
public:
    void fill(Request& request, Request::Buffer buffer) {
        std::array<std::uint8_t, 256> bytes{};
        while (buffer.size != 0) {
            for (auto& byte : bytes) byte = static_cast<std::uint8_t>(next() >> 24U);
            const auto written = request.write(buffer, bytes);
            buffer.address += written;
            buffer.size -= written;
        }
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(state_); }

private:
    // Décalages et « ou » exclusifs de Marsaglia, sur 32 bits.
    std::uint32_t next() noexcept {
        state_ ^= state_ << 13U;
        state_ ^= state_ >> 17U;
        state_ ^= state_ << 5U;
        return state_;
    }

    std::uint32_t state_{0x2545'f491};
};

} // namespace ravenemu::n3ds
