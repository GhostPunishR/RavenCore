#include "common/state_container.hpp"

#include <cstring>
#include <limits>

namespace ravenemu::libretro {

StatePacker::StatePacker(std::uint8_t* out, std::size_t capacity, std::size_t count) noexcept
    : out_(out), capacity_(capacity) {
    std::memset(out_, 0, capacity_);
    out_[0] = 'R'; out_[1] = 'V'; out_[2] = 'L'; out_[3] = static_cast<std::uint8_t>('0' + count);
}

bool StatePacker::add(std::span<const std::uint8_t> state) noexcept {
    // offset_ <= capacity_ : the subtraction cannot wrap.
    if (state.size() + 4 > capacity_ - offset_ || state.size() > std::numeric_limits<std::uint32_t>::max()) return false;
    const auto length = static_cast<std::uint32_t>(state.size());
    for (unsigned i = 0; i < 4; ++i)
        out_[offset_ + i] = static_cast<std::uint8_t>(length >> (8U * i));
    std::memcpy(out_ + offset_ + 4, state.data(), state.size());
    offset_ += 4 + state.size();
    return true;
}

std::optional<std::vector<std::span<const std::uint8_t>>> unpack_states(const std::uint8_t* bytes, std::size_t size,
                                                                        std::size_t count) {
    if (size < 4) return std::nullopt;
    const auto digit = static_cast<std::uint8_t>('0' + count);
    if (bytes[0] != 'R' || bytes[1] != 'V' || bytes[2] != 'L' || bytes[3] != digit) return std::nullopt;
    std::vector<std::span<const std::uint8_t>> states;
    for (std::size_t offset = 4; states.size() < count;) {
        if (size - offset < 4) return std::nullopt;
        std::uint32_t length = 0;
        for (unsigned i = 0; i < 4; ++i)
            length |= static_cast<std::uint32_t>(bytes[offset + i]) << (8U * i);
        if (length > size - offset - 4) return std::nullopt;
        states.emplace_back(bytes + offset + 4, length);
        offset += 4 + length;
    }
    return states;
}

} // namespace ravenemu::libretro
