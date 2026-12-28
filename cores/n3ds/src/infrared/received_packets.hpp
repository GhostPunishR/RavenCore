#pragma once

#include "applets/shared_block.hpp"

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <vector>

// Messages reçus par infrarouge, rangés dans la mémoire que le programme partage, d'après
// 3dbrew (« IRUSER Shared Memory ») : la position et la taille de chacun, puis leurs
// octets, qui reviennent au début une fois arrivés au bout.
namespace ravenemu::n3ds {

class ReceivedPackets {
public:
    static constexpr std::uint32_t info_size = 0x10;   // ce que le programme peut lire de la file
    static constexpr std::uint32_t entry_size = 8;     // position et taille d'un message
    static constexpr std::uint32_t most_messages = 0x1000;

    ReceivedPackets() = default;
    // `begin` : place de la file ; `shows_info` : précédée de ce que le programme en lit.
    ReceivedPackets(std::uint32_t begin, std::uint32_t size, std::uint32_t capacity, bool shows_info) noexcept
        : begin_(begin), size_(size), capacity_(capacity), shows_info_(shows_info) {}

    [[nodiscard]] static constexpr bool valid(std::uint32_t size, std::uint32_t capacity) noexcept {
        return capacity != 0 && capacity <= most_messages && capacity < size / entry_size;
    }
    // Emballe le message et le range ; faux, et il est perdu, si la place manque.
    bool add(const SharedBlock& memory, std::uint8_t network, std::span<const std::uint8_t> payload);
    // Ôte les plus anciens, que le programme a lus.
    void release(const SharedBlock& memory, std::uint32_t count);
    void clear(const SharedBlock& memory) { release(memory, capacity_); }
    void show(const SharedBlock& memory) const;

    template <class Archive>
    void serialize(Archive& archive) {
        archive(begin_, size_, capacity_, shows_info_, first_, next_byte_, used_);
        archive.require(capacity_ == 0 || (valid(size_, capacity_) && first_ < capacity_ && next_byte_ < room() && used_ <= room()));
        archive.dynamic(sizes_, capacity_);
        archive.require(std::accumulate(sizes_.begin(), sizes_.end(), std::uint64_t{0}) == used_);
    }
    [[nodiscard]] bool fits(const SharedBlock& memory) const noexcept {
        return memory.contains(begin_, size_) && (!shows_info_ || begin_ >= info_size);
    }

private:
    [[nodiscard]] std::uint32_t room() const noexcept { return size_ - capacity_ * entry_size; }

    std::uint32_t begin_{}, size_{}, capacity_{};
    bool shows_info_{};
    std::uint32_t first_{};      // rang du plus ancien message
    std::uint32_t next_byte_{};  // place du prochain
    std::uint32_t used_{};       // octets occupés
    std::vector<std::uint32_t> sizes_;
};

} // namespace ravenemu::n3ds
