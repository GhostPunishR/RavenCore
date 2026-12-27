#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

// Les commandes que le RDP a déjà lues sans les avoir exécutées. La console en
// prend jusqu'à 240 octets d'avance : la place d'une courte liste, qu'un
// programme peut donc réécrire aussitôt après l'avoir donnée.
namespace ravenemu::n64 {

class CommandQueue {
public:
    static constexpr std::size_t capacity = 30; // mots de 64 bits

    [[nodiscard]] std::size_t size() const noexcept { return last_ - first_; }
    [[nodiscard]] bool full() const noexcept { return size() == capacity; }

    void push(std::uint64_t word) noexcept {
        if (last_ == words_.size()) { // tout ramener au début : une commande se lit d'un seul tenant
            std::copy(words_.begin() + static_cast<std::ptrdiff_t>(first_), words_.end(), words_.begin());
            last_ -= first_;
            first_ = 0;
        }
        words_[last_++] = word;
    }
    [[nodiscard]] std::span<const std::uint64_t> front(std::size_t count) const noexcept { return {words_.data() + first_, count}; }
    void pop(std::size_t count) noexcept { first_ += count; }

    template <class Archive>
    void serialize(Archive& archive) {
        auto count = static_cast<std::uint8_t>(size());
        archive(count);
        archive.require(count <= capacity);
        if constexpr (Archive::loading) {
            first_ = 0;
            last_ = count;
        }
        for (std::size_t i = first_; i < last_; ++i) archive(words_[i]);
    }

private:
    std::array<std::uint64_t, 8 * capacity> words_{};
    std::size_t first_ = 0;
    std::size_t last_ = 0;
};

} // namespace ravenemu::n64
