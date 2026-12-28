#pragma once

#include "memory/address_space.hpp"

#include <algorithm>
#include <cstdint>
#include <span>

// Transfert par morceaux égaux séparés d'un saut : les lignes d'une image plus
// étroite que son tampon, par exemple. Les adresses sont celles du programme.
namespace ravenemu::n3ds {

class GappedTransfer {
public:
    GappedTransfer() = default;
    // `size` octets en tout, par morceaux de `unit` octets ; le saut peut être négatif.
    GappedTransfer(std::uint32_t address, std::uint32_t size, std::uint32_t unit, std::int32_t gap) noexcept
        : address_(address), left_(size), unit_(unit == 0 ? size : unit), gap_(gap), unit_left_(unit_) {}

    // Déplacent la suite du transfert ; faux s'il n'en reste pas assez ou si elle sort
    // de la mémoire du programme.
    [[nodiscard]] bool read(const AddressSpace& space, std::span<std::uint8_t> bytes) {
        return pieces(bytes.size(), [&](std::uint32_t address, std::size_t done, std::uint32_t count) {
            if (!space.readable(address, count)) return false;
            space.read_bytes(address, bytes.subspan(done, count));
            return true;
        });
    }
    [[nodiscard]] bool write(AddressSpace& space, std::span<const std::uint8_t> bytes) {
        return pieces(bytes.size(), [&](std::uint32_t address, std::size_t done, std::uint32_t count) {
            if (!space.writable(address, count)) return false;
            space.write_bytes(address, bytes.subspan(done, count));
            return true;
        });
    }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(address_, left_, unit_, gap_, unit_left_);
        archive.require(left_ == 0 || (unit_left_ != 0 && unit_left_ <= unit_));
    }

private:
    template <class Move>
    bool pieces(std::size_t size, Move move) {
        if (size > left_) return false;
        for (std::size_t done = 0; done < size;) {
            const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(size - done, unit_left_));
            if (!move(address_, done, count)) return false;
            done += count;
            address_ += count;
            left_ -= count;
            unit_left_ -= count;
            if (unit_left_ != 0) continue;
            address_ += static_cast<std::uint32_t>(gap_);
            unit_left_ = unit_;
        }
        return true;
    }

    std::uint32_t address_{};
    std::uint32_t left_{};
    std::uint32_t unit_{};
    std::int32_t gap_{};
    std::uint32_t unit_left_{};
};

} // namespace ravenemu::n3ds
