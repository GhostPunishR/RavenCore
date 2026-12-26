#pragma once

#include "support/big_endian.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// La mémoire centrale : 4 Mio, ou 8 Mio avec l'Expansion Pak. Au-delà, le
// circuit ne répond pas : les lectures donnent zéro et les écritures se
// perdent, sans miroir.
namespace ravenemu::n64 {

class Rdram {
public:
    static constexpr std::size_t standard_size = 4U * 1024U * 1024U;
    static constexpr std::size_t expanded_size = 8U * 1024U * 1024U;

    explicit Rdram(std::size_t size = expanded_size) : bytes_(size, 0) {}

    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::span<std::uint8_t> bytes() noexcept { return bytes_; }
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return bytes_; }

    // `address` est aligné sur la taille de T.
    template <std::unsigned_integral T>
    [[nodiscard]] T read(std::uint32_t address) const noexcept {
        return address < bytes_.size() ? load_big_endian<T>(bytes_.data() + address) : T{0};
    }
    template <std::unsigned_integral T>
    void write(std::uint32_t address, T value) noexcept {
        if (address < bytes_.size()) store_big_endian<T>(bytes_.data() + address, value);
    }

    // Octets d'un DMA, un par un hors des limites, en bloc sinon.
    void copy_in(std::uint32_t address, std::span<const std::uint8_t> source) noexcept {
        if (address >= bytes_.size()) return;
        const auto count = std::min(source.size(), bytes_.size() - address);
        std::copy_n(source.begin(), count, bytes_.begin() + static_cast<std::ptrdiff_t>(address));
    }
    void copy_out(std::uint32_t address, std::span<std::uint8_t> target) const noexcept {
        const auto count = address < bytes_.size() ? std::min(target.size(), bytes_.size() - address) : std::size_t{0};
        if (count != 0) std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(address), count, target.begin());
        std::fill(target.begin() + static_cast<std::ptrdiff_t>(count), target.end(), std::uint8_t{0});
    }

private:
    std::vector<std::uint8_t> bytes_;
};

} // namespace ravenemu::n64
