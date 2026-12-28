#pragma once

#include "services/request.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>

// Numéros qu'un service donne au programme pour ses connexions ou ses
// certificats. Un numéro rendu n'est pas repris aussitôt.
namespace ravenemu::n3ds {

class NumberPool {
public:
    [[nodiscard]] std::optional<std::uint32_t> take() {
        if (used_.size() >= capacity) return std::nullopt;
        while (next_ == 0 || used_.contains(next_)) next_ = (next_ + 1U) & largest;
        used_.insert(next_);
        return next_++;
    }
    [[nodiscard]] bool contains(std::uint32_t number) const { return used_.contains(number); }
    bool give_back(std::uint32_t number) { return used_.erase(number) != 0; }
    void clear() { used_.clear(); }
    // Donne un numéro au programme, ou lui répond qu'il n'en reste plus.
    void answer(Request& request, result::Module module) {
        const auto number = take();
        if (!number)
            return request.reply(result::make(result::Level::permanent, result::Summary::out_of_resource, module,
                                              result::out_of_memory_value));
        request.reply(result::success, 2);
        request.set(2, *number);
    }

    template <class Archive>
    void serialize(Archive& archive) {
        auto count = static_cast<std::uint32_t>(used_.size());
        archive(count, next_);
        archive.require(count <= capacity);
        if constexpr (Archive::loading) {
            used_.clear();
            for (std::uint32_t number = 0; count != 0; --count) {
                archive(number);
                archive.require(used_.insert(number).second);
            }
        } else {
            for (auto number : used_) archive(number);
        }
    }

private:
    static constexpr std::size_t capacity = 64;
    static constexpr std::uint32_t largest = 0x7fff'ffff;

    std::set<std::uint32_t> used_;
    std::uint32_t next_{1};
};

} // namespace ravenemu::n3ds
