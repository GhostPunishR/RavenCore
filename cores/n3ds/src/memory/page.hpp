#pragma once

#include <cstdint>

// Les pages de 4 Kio de la mémoire virtuelle.
namespace ravenemu::n3ds {

inline constexpr std::uint32_t page_size = 0x1000;

[[nodiscard]] constexpr std::uint64_t page_aligned(std::uint64_t size) noexcept {
    return (size + page_size - 1U) & ~std::uint64_t{page_size - 1U};
}

} // namespace ravenemu::n3ds
