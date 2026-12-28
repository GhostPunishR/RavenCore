#pragma once

#include "kernel/object.hpp"

#include <cstdint>
#include <memory>
#include <vector>

// Poignées du programme : un numéro de case, et un compteur qui distingue les
// occupants successifs d'une même case.
namespace ravenemu::n3ds {

using Handle = std::uint32_t;
inline constexpr Handle current_thread_handle = 0xffff'8000;
inline constexpr Handle current_process_handle = 0xffff'8001;

class HandleTable {
public:
    static constexpr std::size_t capacity = 1024;

    // Rend 0 si la table est pleine.
    Handle add(std::shared_ptr<Object> object) {
        std::size_t slot = 0;
        while (slot < entries_.size() && entries_[slot].object) ++slot;
        if (slot == capacity) return 0;
        if (slot == entries_.size()) entries_.emplace_back();
        entries_[slot] = {std::move(object), next_generation_};
        next_generation_ = next_generation_ % largest_generation + 1U;
        return entries_[slot].generation << slot_bits | static_cast<Handle>(slot);
    }

    [[nodiscard]] std::shared_ptr<Object> find(Handle handle) const {
        const auto slot = handle & ((1U << slot_bits) - 1U);
        if (slot >= entries_.size() || entries_[slot].generation != handle >> slot_bits) return nullptr;
        return entries_[slot].object;
    }

    bool remove(Handle handle) {
        if (!find(handle)) return false;
        entries_[handle & ((1U << slot_bits) - 1U)].object.reset();
        return true;
    }
    template <class Archive>
    void serialize(Archive& archive) {
        auto count = static_cast<std::uint32_t>(entries_.size());
        archive(count, next_generation_);
        archive.require(count <= capacity && next_generation_ != 0 && next_generation_ <= largest_generation);
        if constexpr (Archive::loading) entries_.assign(count, {});
        for (auto& [object, generation] : entries_) {
            archive.optional_object(object);
            archive(generation);
            archive.require(generation <= largest_generation);
        }
    }

private:
    static constexpr unsigned slot_bits = 15;
    static constexpr std::uint32_t largest_generation = 0x7fff;  // le bit 31 reste nul, comme sur la console
    struct Entry {
        std::shared_ptr<Object> object;
        std::uint32_t generation{};
    };
    std::vector<Entry> entries_;
    std::uint32_t next_generation_{1};
};

} // namespace ravenemu::n3ds
