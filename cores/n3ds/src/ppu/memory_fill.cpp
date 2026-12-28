#include "ppu/memory_fill.hpp"

#include <algorithm>
#include <array>

namespace ravenemu::n3ds {

void fill_memory(std::span<std::uint8_t> memory, std::uint32_t value, std::uint32_t control) noexcept {
    constexpr std::array<std::size_t, 4> widths{2, 3, 4, 3};
    const auto width = widths[control >> 8U & 3U];
    for (std::size_t index = 0; index < std::min(width, memory.size()); ++index)
        memory[index] = static_cast<std::uint8_t>(value >> (8U * index));
    // Le début déjà rempli double à chaque copie.
    for (auto done = width; done < memory.size(); done *= 2)
        std::copy_n(memory.begin(), std::min(done, memory.size() - done), memory.begin() + static_cast<std::ptrdiff_t>(done));
}

} // namespace ravenemu::n3ds
